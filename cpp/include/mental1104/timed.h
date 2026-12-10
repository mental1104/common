#ifndef __MENTAL1104_TIMED
#define __MENTAL1104_TIMED

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "mental1104/std/environment/compiler_support.h"

namespace mental1104 {
/// 主模板声明；函数类型的包装由下方偏特化实现。
template <typename T> class Timed;

namespace detail {
/// 以存储目标的左值形式推导 INVOKE 返回类型，兼容函数对象和成员指针。
#if M1104_HAS_CXX17
template <typename F, typename... Args>
using timed_invoke_result_t =
    typename std::invoke_result<typename std::decay<F>::type &, Args...>::type;
#else
template <typename F, typename... Args>
using timed_invoke_result_t =
    typename std::result_of<typename std::decay<F>::type &(Args...)>::type;
#endif

/// 引用目标只接受原始引用结果及可直接绑定的标准转换。
/// 同时检查引用可转换性与所指类型的指针可转换性，保留 cv/派生到基类
/// 转换，排除数值转换和用户定义转换形成的临时对象。保守拒绝通过用户
/// 转换返回引用的适配；不判断原始目标自身返回的引用是否已经悬空。
template <typename R, typename Actual>
struct timed_reference_compatible
    : std::integral_constant<bool,
          !std::is_reference<R>::value ||
              (std::is_reference<Actual>::value &&
                  std::is_convertible<Actual, R>::value &&
                  std::is_convertible<
                      typename std::add_pointer<
                          typename std::remove_reference<Actual>::type>::type,
                      typename std::add_pointer<typename std::remove_reference<
                          R>::type>::type>::value)> {};

/// 无调用结果的目标不参与适配；nullptr 例外，继续按空 std::function 处理。
template <typename Signature, typename F, typename = void>
struct timed_safe_return
    : std::is_same<typename std::decay<F>::type, std::nullptr_t> {};

/// 按 std::function 中目标的左值调用方式推导实际返回类型，再约束引用安全性。
template <typename R, typename... Args, typename F>
struct timed_safe_return<R(Args...), F,
    typename std::enable_if<timed_reference_compatible<R,
        timed_invoke_result_t<F, Args...>>::value>::type> : std::true_type {};

/// 仅函数签名可用于新工厂入口；同时检查目标可复制及 std::function 适配能力。
/// 不直接对任意 Signature 实例化 std::function，避免干扰旧 make_timed<R> 调用。
template <typename Signature, typename F>
struct timed_callable_compatible : std::false_type {};

/// 检查固定函数签名对应的可复制目标，明确排除 move-only 可调用对象。
template <typename R, typename... Args, typename F>
struct timed_callable_compatible<R(Args...), F>
    : std::integral_constant<bool,
          std::is_copy_constructible<typename std::decay<F>::type>::value &&
              std::is_constructible<typename std::decay<F>::type,
                  F &&>::value &&
              std::is_constructible<std::function<R(Args...)>, F &&>::value &&
              timed_safe_return<R(Args...), F>::value> {};

/// 自动推导只识别单一、非模板且无引用限定的普通或 const 调用运算符。
/// 其他可调用对象由显式函数签名入口适配，不枚举完整成员函数类型体系。
template <typename Member>
struct timed_call_signature {};

/// 从可修改状态的调用运算符提取函数签名。
template <typename C, typename R, typename... Args>
struct timed_call_signature<R (C::*)(Args...)> {
    using type = R(Args...);
};

/// 从只读调用运算符提取函数签名，包括普通 Lambda 和 std::function。
template <typename C, typename R, typename... Args>
struct timed_call_signature<R (C::*)(Args...) const> {
    using type = R(Args...);
};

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
} // namespace detail

// 针对函数类型 T = R(Args...) 的部分特化
/// 包装具有确定参数和返回类型的函数；输出由已编译核心提供。
template <typename R, typename... Args>
class Timed<R(Args...)> {
public:
    /// 用单调时钟测量被包装函数并在正常返回时输出耗时，异常继续传播。
    /// @param args 按声明类型转发；值参数移动，引用保留原类别。
    /// @return 被包装函数的值或原引用；引用不延长所指对象的生命周期。
    R operator()(Args... args) {
        detail::print_timed_enter(this->name);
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
        detail::print_timed_exit_for_name(this->name, duration.count());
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
        detail::print_timed_exit_for_name(this->name, duration.count());
        return std::forward<Result>(result);
    }

  Timed(std::function<R(Args...)> func, std::string name)
      : func{std::move(func)}, name{std::move(name)} {}
  std::function<R(Args...)> func;
  std::string name;

  template <typename Signature, typename F>
  friend typename std::enable_if<
      detail::timed_callable_compatible<Signature, F>::value,
      Timed<Signature>>::type
  make_timed(F &&func, const std::string &name);
};

// 针对返回类型为void的函数进行部分特化
/// 包装无返回值的函数；模板负责调用，库负责计时消息输出。
template <typename... Args> class Timed<void(Args...)> {
public:
  /// 用单调时钟测量被包装函数并在正常返回时输出耗时，异常继续传播。
  /// @param args 按声明类型接收参数；值参数向被包装函数移动，引用保留原引用类别。
  void operator()(Args... args) {
    detail::print_timed_enter(this->name);
    auto start = std::chrono::steady_clock::now();
    func(std::forward<Args>(args)...); // 不需要保存返回值
    auto end = std::chrono::steady_clock::now();
    std::chrono::duration<double> duration = end - start;
    detail::print_timed_exit_for_name(this->name, duration.count());
  }

private:
  Timed(std::function<void(Args...)> func, std::string name)
      : func{std::move(func)}, name{std::move(name)} {}

  std::function<void(Args...)> func;
  std::string name;

  template <typename Signature, typename F>
  friend typename std::enable_if<
      detail::timed_callable_compatible<Signature, F>::value,
      Timed<Signature>>::type
  make_timed(F &&func, const std::string &name);
};

/// 按显式函数签名创建通用计时包装器，例如 make_timed<int(int)>(callable)。
/// 目标必须可复制且能适配 std::function<Signature>；不支持 move-only 目标。
/// 引用返回签名要求目标实际返回引用，并能通过所指类型的指针转换直接绑定；
/// 保留 cv/派生到基类转换，保守拒绝用户定义转换，不检测目标自身的悬空引用。
/// 左值目标复制，右值目标转入存储；复制 Timed 会复制目标自身的状态，
/// 捕获的引用、指针及 std::ref 仍按原目标的语义共享外部状态。
/// 空 std::function、空函数指针及 nullptr 保持为空；调用时输出进入消息后
/// 抛出 std::bad_function_call，不输出退出消息。目标抛出的异常原样传播。
/// @param func 可适配指定签名的可复制目标，引用捕获的生命周期由调用方保证。
/// @param name 函数显示名称，复制到包装器，默认空名称。
/// @return 按值返回拥有 std::function 及名称的包装器，布局与原包装器一致。
template <typename Signature, typename F>
typename std::enable_if<detail::timed_callable_compatible<Signature, F>::value,
    Timed<Signature>>::type
make_timed(F &&func, const std::string &name = std::string()) {
    return Timed<Signature>(
        std::function<Signature>(std::forward<F>(func)), name);
}

/// 创建返回值函数的计时包装器，委托给前面已声明的显式签名工厂。
/// @param func 被包装的函数指针，调用包装器时必须有效。
/// @param name 函数显示名称，复制到包装器；默认使用空名称。
/// @return 按值返回持有函数和名称的计时包装器。
template <typename R, typename... Args>
Timed<R(Args...)> make_timed(R (*func)(Args...),
    const std::string &name = std::string()) {
    return make_timed<R(Args...)>(func, name);
}

/// 创建无返回值函数的计时包装器，委托给显式签名工厂。
/// @param func 被包装的函数指针，调用包装器时必须有效。
/// @param name 函数显示名称，复制到包装器；默认使用空名称。
/// @return 按值返回持有函数和名称的计时包装器。
template <typename... Args>
Timed<void(Args...)> make_timed(void (*func)(Args...),
    const std::string &name = std::string()) {
    return make_timed<void(Args...)>(func, name);
}

/// 为具有单一非模板 operator() 的目标自动推导函数签名。
/// 支持无捕获/有捕获 Lambda、有状态仿函数及 std::function；限定为无引用
/// 限定的普通或 const operator()。重载/泛型调用运算符、std::bind 等请使用
/// make_timed<Signature>。可复制性、状态及空目标语义与显式签名入口一致。
/// @param func 可复制目标，左值复制，右值转入，引用捕获须在调用期间有效。
/// @param name 函数显示名称，复制到包装器，默认空名称。
/// @return 按推导签名创建的计时包装器。
template <typename F,
    typename Signature = typename detail::timed_call_signature<
        decltype(&std::decay<F>::type::operator())>::type>
auto make_timed(F &&func, const std::string &name = std::string())
    -> decltype(make_timed<Signature>(std::forward<F>(func), name)) {
    return make_timed<Signature>(std::forward<F>(func), name);
}
} // namespace mental1104

#endif
