#ifndef MENTAL1104_TIMED_H
#define MENTAL1104_TIMED_H

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

#include "mental1104/foundation/std/callable_traits.h"

namespace mental1104 {
/// 主模板声明；函数类型的包装由下方偏特化实现。
template <typename T>
class Timed;

/// 同步观测事件类型；目标抛出异常时仅发送 Enter。
/// Exit 仅表示目标正常返回，不保证后续返回值传递或调用方接收结果必然成功。
enum class TimedEventType { Enter, Exit };

/// 一次计时通知的拥有值快照；duration 仅在 Exit 有效，Enter 中置零。
/// 回调收到的事件引用仅在该次回调内有效，需保留时应复制整个事件。
/// 源码/ABI 变更：不再提供
/// name，业务上下文由观察者自身持有；旧代码须迁移并重编译。
struct TimedEvent {
    TimedEventType type;
    std::chrono::duration<double> duration;
};

/// 在调用线程同步消费事件；空回调禁用通知，异常被计时器隔离。
/// 复制包装器会复制回调状态，引用捕获仍共享外部对象。自定义观察者负责
/// 自身及共享状态的线程安全，且不能保存事件引用或让引用捕获先于调用销毁。
using TimedObserver = std::function<void(const TimedEvent &)>;

TimedObserver make_console_timed_observer(std::string name = std::string());

namespace detail {
void notify_timed(const TimedObserver &observer, TimedEventType type,
    std::chrono::duration<double> duration) noexcept;

/// 仅函数签名可用于新工厂入口；同时检查目标可复制及 std::function 适配能力。
/// 不直接对任意 Signature 实例化 std::function，避免干扰旧 make_timed<R> 调用。
template <typename Signature, typename F>
struct timed_callable_compatible : std::false_type {};

/// Timed 的具体策略：std::function 存储，按 decay 后目标的左值形式调用；
/// nullptr 允许构造为空目标，其他目标必须满足安全返回约束。
template <typename R, typename... Args, typename F>
struct timed_callable_compatible<R(Args...), F>
    : std::integral_constant<bool,
          is_std_function_constructible<R(Args...), F>::value &&
              (std::is_same<typename std::decay<F>::type,
                   std::nullptr_t>::value ||
                  is_callable_return_compatible<R,
                      typename std::decay<F>::type &, Args...>::value)> {};

void print_timed_enter(const std::string &name);
void print_timed_exit(const std::string &label, double seconds);
void print_timed_exit_for_name(const std::string &name, double seconds);
}  // namespace detail

// 针对函数类型 T = R(Args...) 的部分特化
/// 包装具有确定参数和返回类型的函数，由实例观察者消费计时事件。
/// ABI：移除名称成员改变布局，跨二进制边界的使用者须统一重编译。
template <typename R, typename... Args>
class Timed<R(Args...)> {
public:
    R operator()(Args... args) {
        detail::notify_timed(this->observer, TimedEventType::Enter,
            std::chrono::duration<double>::zero());
        return this->invoke(
            std::is_rvalue_reference<R>(), std::forward<Args>(args)...);
    }

private:
    template <typename Result = R>
    Result invoke(std::false_type, Args &&...args) {
        auto start = std::chrono::steady_clock::now();
        Result result = this->func(std::forward<Args>(args)...);
        auto end = std::chrono::steady_clock::now();
        std::chrono::duration<double> duration = end - start;
        detail::notify_timed(this->observer, TimedEventType::Exit, duration);
        return result;
    }

    template <typename Result = R>
    Result invoke(std::true_type, Args &&...args) {
        auto start = std::chrono::steady_clock::now();
        Result result = this->func(std::forward<Args>(args)...);
        auto end = std::chrono::steady_clock::now();
        std::chrono::duration<double> duration = end - start;
        detail::notify_timed(this->observer, TimedEventType::Exit, duration);
        return std::forward<Result>(result);
    }

    Timed(std::function<R(Args...)> func, TimedObserver observer)
        : func{std::move(func)}, observer{std::move(observer)} {}
    std::function<R(Args...)> func;
    TimedObserver observer;

    template <typename Signature, typename F>
    friend typename std::enable_if<
        detail::timed_callable_compatible<Signature, F>::value,
        Timed<Signature>>::type
    make_timed(F &&func, TimedObserver observer);
};

// 针对返回类型为void的函数进行部分特化
/// 包装无返回值的函数，只持有目标与观察者；布局变更要求使用者统一重编译。
template <typename... Args>
class Timed<void(Args...)> {
public:
    void operator()(Args... args) {
        detail::notify_timed(this->observer, TimedEventType::Enter,
            std::chrono::duration<double>::zero());
        auto start = std::chrono::steady_clock::now();
        this->func(std::forward<Args>(args)...);  // 不需要保存返回值
        auto end = std::chrono::steady_clock::now();
        std::chrono::duration<double> duration = end - start;
        detail::notify_timed(this->observer, TimedEventType::Exit, duration);
    }

private:
    Timed(std::function<void(Args...)> func, TimedObserver observer)
        : func{std::move(func)}, observer{std::move(observer)} {}

    std::function<void(Args...)> func;
    TimedObserver observer;

    template <typename Signature, typename F>
    friend typename std::enable_if<
        detail::timed_callable_compatible<Signature, F>::value,
        Timed<Signature>>::type
    make_timed(F &&func, TimedObserver observer);
};

template <typename Signature, typename F>
typename std::enable_if<detail::timed_callable_compatible<Signature, F>::value,
    Timed<Signature>>::type
make_timed(F &&func, TimedObserver observer = make_console_timed_observer()) {
    return Timed<Signature>(
        std::function<Signature>(std::forward<F>(func)), std::move(observer));
}

template <typename R, typename... Args>
Timed<R(Args...)> make_timed(R (*func)(Args...),
    TimedObserver observer = make_console_timed_observer()) {
    return make_timed<R(Args...)>(func, std::move(observer));
}

template <typename... Args>
Timed<void(Args...)> make_timed(void (*func)(Args...),
    TimedObserver observer = make_console_timed_observer()) {
    return make_timed<void(Args...)>(func, std::move(observer));
}

template <typename F, typename Signature = typename std::enable_if<
                          std::is_class<typename std::decay<F>::type>::value,
                          callable_signature_t<F>>::type>
auto make_timed(
    F &&func, TimedObserver observer = make_console_timed_observer())
    -> decltype(make_timed<Signature>(
        std::forward<F>(func), std::move(observer))) {
    return make_timed<Signature>(std::forward<F>(func), std::move(observer));
}

}  // namespace mental1104

#endif  // MENTAL1104_TIMED_H
