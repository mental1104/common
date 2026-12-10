#ifndef MENTAL1104_TIMED_H
#define MENTAL1104_TIMED_H

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

#include "mental1104/std/callable_traits.h"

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

/// 创建自行拥有名称的控制台观察者，名称不会进入 Timed 或 TimedEvent。
/// @param name 显示名称，按值接收并转入观察者；省略时为无名称输出。
/// @return 可复制的同步观察者，保留旧控制台格式；构造/复制异常仍可传播。
TimedObserver make_console_timed_observer(std::string name = std::string());

namespace detail {
/// 尽力发送通知；事件构造、观察者及其输出异常均在此边界被隔离。
/// @param observer 实例持有的回调，空回调直接跳过，不复制回调。
/// @param type Enter 或正常完成后的 Exit。
/// @param duration 原始耗时，Enter 时无效；通知开销不纳入该数值。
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

/// 输出计时包装器的进入消息。
/// @param name 调用期间有效的函数显示名称。
void print_timed_enter(const std::string &name);
/// 兼容旧已编译调用方，原样输出已拼接的标签，保留原固定小数格式。
/// @param label 名称及 with 前缀，不保存引用。
/// @param seconds 本次执行耗时，单位为秒。
void print_timed_exit(const std::string &label, double seconds);
/// 根据原始函数名称输出退出消息，空名称时不添加名称分隔空格。
/// @param name 调用期间有效的原始函数名称，不含 with 前缀，不保存引用。
/// @param seconds 本次执行耗时，单位为秒。
void print_timed_exit_for_name(const std::string &name, double seconds);
}  // namespace detail

// 针对函数类型 T = R(Args...) 的部分特化
/// 包装具有确定参数和返回类型的函数，由实例观察者消费计时事件。
/// ABI：移除名称成员改变布局，跨二进制边界的使用者须统一重编译。
template <typename R, typename... Args>
class Timed<R(Args...)> {
public:
    /// 用单调时钟测量目标，正常返回时通知 Exit，目标异常继续传播。
    /// @param args 按声明类型转发；值参数移动，引用保留原类别。
    /// @return 被包装函数的值或原引用；引用不延长所指对象的生命周期。
    R operator()(Args... args) {
        detail::notify_timed(this->observer, TimedEventType::Enter,
            std::chrono::duration<double>::zero());
        return this->invoke(
            std::is_rvalue_reference<R>(), std::forward<Args>(args)...);
    }

private:
    /// 值与左值引用路径：保留具名局部值的 NRVO/隐式移动，不强制移动结果。
    /// @param args 已接收参数的转发引用，不额外构造参数副本。
    /// @return 目标返回的值或左值引用；目标异常原样传播，异常时无退出消息。
    template <typename Result = R>
    Result invoke(std::false_type, Args &&...args) {
        auto start = std::chrono::steady_clock::now();
        Result result = this->func(std::forward<Args>(args)...);
        auto end = std::chrono::steady_clock::now();
        std::chrono::duration<double> duration = end - start;
        detail::notify_timed(this->observer, TimedEventType::Exit, duration);
        return result;
    }

    /// 右值引用路径：具名引用表达式是左值，在 C++11/14 显式恢复返回类别。
    /// @param args 已接收参数的转发引用，不额外构造参数副本。
    /// @return 目标对象的右值引用，不转移所有权也不延长生命周期。
    template <typename Result = R>
    Result invoke(std::true_type, Args &&...args) {
        auto start = std::chrono::steady_clock::now();
        Result result = this->func(std::forward<Args>(args)...);
        auto end = std::chrono::steady_clock::now();
        std::chrono::duration<double> duration = end - start;
        detail::notify_timed(this->observer, TimedEventType::Exit, duration);
        return std::forward<Result>(result);
    }

    /// 只持有目标与观察者，构造异常仍可传播。
    /// @param func 已完成类型擦除的目标，移动到实例。
    /// @param observer 实例回调，移动到实例；空时不发送通知。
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
    /// 用单调时钟测量目标，正常返回时通知 Exit，目标异常继续传播。
    /// @param args
    /// 按声明类型接收参数；值参数向被包装函数移动，引用保留原引用类别。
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
    /// 只持有目标与观察者，构造异常仍可传播。
    /// @param func 已完成类型擦除的目标，移动到实例。
    /// @param observer 实例回调，移动到实例；空时不发送通知。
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

/// 主构造入口：显式签名及实例观察者，普通值保留隐式移动，引用适配保守检查。
/// 不支持 move-only 目标；观察者按值复制/转入。通知异常不影响目标；目标异常
/// 不发送 Exit。构造/复制异常仍传播。空 TimedObserver 禁用通知。
/// 源码迁移：删除旧 (callable, name, custom_observer)，回调须自行捕获上下文；
/// TimedEvent.name 已移除，Timed/TimedEvent 布局改变，全部使用者须重新编译。
/// @param func 可复制目标，按值类别转入 std::function；引用捕获须保持有效。
/// @param observer 实例观察者，默认无名称控制台，显式空回调禁用通知。
/// @return 仅拥有目标与观察者的计时包装器。
template <typename Signature, typename F>
typename std::enable_if<detail::timed_callable_compatible<Signature, F>::value,
    Timed<Signature>>::type
make_timed(F &&func, TimedObserver observer = make_console_timed_observer()) {
    return Timed<Signature>(
        std::function<Signature>(std::forward<F>(func)), std::move(observer));
}

/// 名称兼容入口：将名称转换为观察者状态，不进入计时核心。
/// @param func 可复制目标，按原值类别转入主入口。
/// @param name 显示名称，复制给控制台观察者。
/// @return 使用具名控制台观察者的包装器。
template <typename Signature, typename F>
typename std::enable_if<detail::timed_callable_compatible<Signature, F>::value,
    Timed<Signature>>::type
make_timed(F &&func, const std::string &name) {
    return make_timed<Signature>(
        std::forward<F>(func), make_console_timed_observer(name));
}

/// 普通函数指针委托给显式签名工厂，保留旧显式返回类型和参数包调用。
/// @param func 函数指针，空指针调用时沿用 bad_function_call 语义。
/// @param observer 实例观察者，默认无名称控制台，空回调禁用通知。
/// @return 只持有目标和观察者的包装器。
template <typename R, typename... Args>
Timed<R(Args...)> make_timed(R (*func)(Args...),
    TimedObserver observer = make_console_timed_observer()) {
    return make_timed<R(Args...)>(func, std::move(observer));
}

/// 函数指针的旧名称入口及函数类型保持有效，名称只交给控制台策略。
/// @param func 函数指针，空指针语义保持不变。
/// @param name 显示名称，复制给控制台观察者。
/// @return 具名控制台包装器。
template <typename R, typename... Args>
Timed<R(Args...)> make_timed(R (*func)(Args...), const std::string &name) {
    return make_timed<R(Args...)>(func, make_console_timed_observer(name));
}

/// void 指针入口保留旧版显式参数包选择方式。
/// @param func 函数指针，空指针语义保持不变。
/// @param observer 实例观察者，默认无名称控制台，空回调禁用通知。
/// @return void 计时包装器。
template <typename... Args>
Timed<void(Args...)> make_timed(void (*func)(Args...),
    TimedObserver observer = make_console_timed_observer()) {
    return make_timed<void(Args...)>(func, std::move(observer));
}

/// void 指针的名称兼容入口，名称由控制台观察者拥有。
/// @param func 函数指针，空指针语义保持不变。
/// @param name 显示名称，复制给控制台观察者。
/// @return 具名 void 计时包装器。
template <typename... Args>
Timed<void(Args...)> make_timed(
    void (*func)(Args...), const std::string &name) {
    return make_timed<void(Args...)>(func, make_console_timed_observer(name));
}

/// 类对象自动推导唯一普通/const/noexcept 签名，避免函数类型递归参与重载。
/// 重载、泛型及引用限定运算符使用显式签名；可复制性和返回安全策略与主入口一致。
/// @param func 可复制目标，按原值类别转入，引用捕获须在调用期间有效。
/// @param observer 实例观察者，默认无名称控制台，空回调禁用通知。
/// @return 自动推导签名的计时包装器。
template <typename F, typename Signature = typename std::enable_if<
                          std::is_class<typename std::decay<F>::type>::value,
                          callable_signature_t<F>>::type>
auto make_timed(
    F &&func, TimedObserver observer = make_console_timed_observer())
    -> decltype(make_timed<Signature>(
        std::forward<F>(func), std::move(observer))) {
    return make_timed<Signature>(std::forward<F>(func), std::move(observer));
}

/// 自动推导的名称兼容入口，名称不成为计时数据。
/// @param func 可自动推导签名的可复制目标，引用捕获须保持有效。
/// @param name 显示名称，复制给控制台观察者。
/// @return 具名控制台包装器。
template <typename F, typename Signature = typename std::enable_if<
                          std::is_class<typename std::decay<F>::type>::value,
                          callable_signature_t<F>>::type>
auto make_timed(F &&func, const std::string &name)
    -> decltype(make_timed<Signature>(
        std::forward<F>(func), make_console_timed_observer(name))) {
    return make_timed<Signature>(
        std::forward<F>(func), make_console_timed_observer(name));
}
}  // namespace mental1104

#endif  // MENTAL1104_TIMED_H
