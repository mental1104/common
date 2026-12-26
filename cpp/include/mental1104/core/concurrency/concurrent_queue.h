#ifndef MENTAL1104_CONCURRENCY_CONCURRENT_QUEUE_H
#define MENTAL1104_CONCURRENCY_CONCURRENT_QUEUE_H

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

#include "mental1104/foundation/std/environment/compiler_support.h"

namespace mental1104 {

/// 提供进程内多生产者、多消费者的线程安全 FIFO 队列。
///
/// 容量为 0 时队列无界；正容量队列会在满时阻塞生产者。消费者在队列为空时阻塞，
/// 直到有元素可取或队列关闭。关闭后不再接受新元素，但消费者仍可取完已有元素。
/// 此类使用 C++17 的 std::optional，且不能复制或移动；销毁前必须停止并 join
/// 所有调用线程。 元素的构造、复制、移动和析构可能在持锁期间执行，T
/// 的相关特殊成员函数不得重入此队列。
template <typename T>
class ConcurrentQueue {
public:
    explicit ConcurrentQueue(std::size_t capacity = 0)
        : capacity_(capacity), closed_(false) {}

    ConcurrentQueue(const ConcurrentQueue &) = delete;
    ConcurrentQueue &operator=(const ConcurrentQueue &) = delete;
    ConcurrentQueue(ConcurrentQueue &&) = delete;
    ConcurrentQueue &operator=(ConcurrentQueue &&) = delete;

    template <typename... Args>
    bool emplace(Args &&...args) {
        std::unique_lock<std::mutex> lock(this->mutex_);
        this->not_full_.wait(lock, [this] {
            return this->closed_ || this->capacity_ == 0 ||
                   this->queue_.size() < this->capacity_;
        });

        // close() 与入队操作共用同一把锁，保证关闭后不会再接受新元素。
        if (this->closed_) {
            return false;
        }

        try {
            this->queue_.emplace_back(std::forward<Args>(args)...);
        } catch (...) {
            // 构造失败时队列容量仍可用；继续唤醒其他生产者，避免等待线程滞留。
            lock.unlock();
            this->not_full_.notify_one();
            throw;
        }
        lock.unlock();
        this->not_empty_.notify_one();
        return true;
    }

    bool push(const T &value) { return this->emplace(value); }

    bool push(T &&value) { return this->emplace(std::move(value)); }

    std::optional<T> pop() {
        std::unique_lock<std::mutex> lock(this->mutex_);
        this->not_empty_.wait(
            lock, [this] { return this->closed_ || !this->queue_.empty(); });

        // 关闭只阻止新入队；队列内仍有元素时必须先排空，再向消费者报告结束。
        if (this->queue_.empty()) {
            return std::nullopt;
        }

        std::optional<T> item;
        try {
            item.emplace(std::move_if_noexcept(this->queue_.front()));
        } catch (...) {
            // 元素仍留在队首；继续唤醒其他消费者，让它们有机会完成读取。
            lock.unlock();
            this->not_empty_.notify_one();
            throw;
        }
        this->queue_.pop_front();
        lock.unlock();
        this->not_full_.notify_one();
        return item;
    }

    void close() {
        {
            std::lock_guard<std::mutex> lock(this->mutex_);
            if (this->closed_) {
                return;
            }
            this->closed_ = true;
        }

        // 关闭可能同时解除“队列满”和“队列空”两种等待条件，因此必须唤醒双方所有线程。
        this->not_empty_.notify_all();
        this->not_full_.notify_all();
    }

    std::size_t size() const {
        std::lock_guard<std::mutex> lock(this->mutex_);
        return this->queue_.size();
    }

    bool empty() const {
        std::lock_guard<std::mutex> lock(this->mutex_);
        return this->queue_.empty();
    }

    bool is_closed() const {
        std::lock_guard<std::mutex> lock(this->mutex_);
        return this->closed_;
    }

    std::size_t capacity() const noexcept { return this->capacity_; }

private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable not_empty_;
    std::condition_variable not_full_;
    std::deque<T> queue_;
    bool closed_;
};

}  // namespace mental1104

#endif  // MENTAL1104_CONCURRENCY_CONCURRENT_QUEUE_H
