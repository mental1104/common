#ifndef MENTAL1104_CONCURRENCY_BARRIER_H
#define MENTAL1104_CONCURRENCY_BARRIER_H

#include <cstddef>
#include <utility>

#include "mental1104/foundation/std/compat/barrier_support.h"

#if !M1104_HAS_STD_BARRIER
#include <cassert>
#include <condition_variable>
#include <limits>
#include <mutex>
#endif

namespace mental1104 {
namespace detail {

/// 为 barrier 提供默认的空 completion function。
///
/// 该回调不维护状态且保证 noexcept，使默认 barrier 在每个 phase 完成时
/// 无需执行额外工作。
struct empty_barrier_completion {
    void operator()() noexcept {}
};

}  // namespace detail

#if M1104_HAS_STD_BARRIER

/// 使用标准库 std::barrier 提供可循环复用的线程会合点。
///
/// 仅当编译器、标准库头文件和特性测试宏共同证明实现完整时启用该别名；
/// 其他环境使用下方 C++17 实现，调用方无需按语言版本切换接口。
///
/// @tparam CompletionFunction 每个 phase 完成时调用一次的无参 noexcept
/// 回调类型。
template <class CompletionFunction = detail::empty_barrier_completion>
using barrier = std::barrier<CompletionFunction>;

#else

/// C++17 兼容的可循环复用线程屏障，公共操作与 std::barrier 保持一致。
///
/// 所有 phase 状态由同一把 mutex 保护；最后一个到达者在锁内执行
/// completion function、推进 phase 并重置下一轮计数，随后唤醒等待线程。
/// 同一个对象允许多个参与线程并发调用，但析构前调用方必须保证不再有线程
/// 等待或访问该对象。
///
/// 违反 expected、update、arrival_token 归属等标准前置条件时，Debug 构建
/// 通过 assert 暴露错误；Release 构建行为与 std::barrier 一样未定义。
///
/// @tparam CompletionFunction 每个 phase 完成时调用一次的无参 noexcept
/// 回调类型。
template <class CompletionFunction = detail::empty_barrier_completion>
class barrier {
public:
    /// 表示一次 arrive() 所属 barrier 与 phase 的一次性等待凭证。
    ///
    /// token 只能移动，不能复制；wait() 消费 token 后会清空其 owner，避免同一
    /// 次到达被重复等待。token 不拥有 barrier，调用方必须保证 barrier 的生命
    /// 周期覆盖 token 的创建、移动和消费过程。
    class arrival_token {
    public:
        arrival_token(arrival_token &&other) noexcept
            : owner_(other.owner_), phase_(other.phase_) {
            other.owner_ = NULL;
        }

        arrival_token &operator=(arrival_token &&other) noexcept {
            if (this != &other) {
                this->owner_ = other.owner_;
                this->phase_ = other.phase_;
                other.owner_ = NULL;
            }
            return *this;
        }

        arrival_token(const arrival_token &) = delete;
        arrival_token &operator=(const arrival_token &) = delete;

    private:
        friend class barrier;

        arrival_token(const barrier *owner, std::size_t phase) noexcept
            : owner_(owner), phase_(phase) {}

        /// 创建该凭证的 barrier；wait() 消费后置为 NULL。
        const barrier *owner_;
        /// arrive() 发生时的 phase，用于判断该轮是否已经完成。
        std::size_t phase_;
    };

    static constexpr std::ptrdiff_t max() noexcept {
        return (std::numeric_limits<std::ptrdiff_t>::max)();
    }

    explicit barrier(std::ptrdiff_t expected,
        CompletionFunction completion = CompletionFunction())
        : expected_(expected),
          remaining_(expected),
          phase_(0),
          completion_(std::move(completion)) {
        // completion 发生在同步原语内部，若异常越过该边界会破坏 phase 状态。
        static_assert(noexcept(std::declval<CompletionFunction &>()()),
            "barrier completion must be noexcept");
        assert(expected > 0);
        assert(expected <= max());
    }

    ~barrier() {}

    barrier(const barrier &) = delete;
    barrier &operator=(const barrier &) = delete;
    barrier(barrier &&) = delete;
    barrier &operator=(barrier &&) = delete;

    [[nodiscard]] arrival_token arrive(std::ptrdiff_t update = 1) {
        std::unique_lock<std::mutex> lock(this->mutex_);
        assert(update > 0);
        assert(update <= this->remaining_);

        // 必须在可能推进 phase 前保存编号，确保最后一个到达者拿到的 token 仍然
        // 表示“刚刚完成的 phase”，wait() 因此可以立即返回。
        const std::size_t arrival_phase = this->phase_;
        this->remaining_ -= update;
        if (this->remaining_ == 0) {
            this->complete_phase(lock);
        }

        return arrival_token(this, arrival_phase);
    }

    void wait(arrival_token &&arrival) const {
        assert(arrival.owner_ == this);

        std::unique_lock<std::mutex> lock(this->mutex_);
        const std::size_t arrival_phase = arrival.phase_;
        // 在进入等待前消费 token，避免调用方再次使用同一到达凭证。
        arrival.owner_ = NULL;

        this->condition_.wait(lock,
            [this, arrival_phase] { return this->phase_ != arrival_phase; });
    }

    void arrive_and_wait() {
        arrival_token arrival = this->arrive();
        this->wait(std::move(arrival));
    }

    void arrive_and_drop() {
        std::unique_lock<std::mutex> lock(this->mutex_);
        assert(this->expected_ > 0);
        assert(this->remaining_ > 0);

        --this->expected_;
        --this->remaining_;
        if (this->remaining_ == 0) {
            this->complete_phase(lock);
        }
    }

private:
    void complete_phase(std::unique_lock<std::mutex> &lock) {
        this->completion_();
        ++this->phase_;
        this->remaining_ = this->expected_;

        lock.unlock();
        this->condition_.notify_all();
    }

    /// 保护 expected_、remaining_、phase_ 和 completion_ 的互斥量。
    mutable std::mutex mutex_;
    /// 等待 phase_ 发生变化的条件变量。
    mutable std::condition_variable condition_;
    /// 每个新 phase 需要的参与者数量，可由 arrive_and_drop() 永久减少。
    std::ptrdiff_t expected_;
    /// 当前 phase 尚未提交的到达计数。
    std::ptrdiff_t remaining_;
    /// 当前 phase 编号；递增即表示上一 phase 已完成并可释放等待者。
    std::size_t phase_;
    /// 最后一个到达者在推进每个 phase 前执行的回调。
    CompletionFunction completion_;
};

#endif

}  // namespace mental1104

#endif  // MENTAL1104_CONCURRENCY_BARRIER_H
