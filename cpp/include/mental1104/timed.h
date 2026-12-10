#ifndef __MENTAL1104_TIMED
#define __MENTAL1104_TIMED

#include <chrono>
#include <functional>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>

namespace mental1104 {
/// 主模板声明；函数类型的包装由下方偏特化实现。
template <typename T> class Timed;

namespace detail {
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
              std::is_constructible<std::function<R(Args...)>, F &&>::value> {};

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
  /// @param args 按声明类型接收参数；值参数向被包装函数移动，引用保留原引用类别。
  /// @return 被包装函数返回的值。
  R operator()(Args... args) {
    detail::print_timed_enter(this->name);
    auto start = std::chrono::steady_clock::now();
    R result = func(std::forward<Args>(args)...);
    auto end = std::chrono::steady_clock::now();
    std::chrono::duration<double> duration = end - start;
    detail::print_timed_exit_for_name(this->name, duration.count());
    return result;
  }

private:
  Timed(std::function<R(Args...)> func, std::string name)
      : func{std::move(func)}, name{std::move(name)} {}
  std::function<R(Args...)> func;
  std::string name;

  template <typename U, typename... V>
  friend Timed<U(V...)> make_timed(U (*func)(V...), const std::string &name);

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

  template <typename... V>
  friend Timed<void(V...)> make_timed(void (*func)(V...),
                                      const std::string &name);

  template <typename Signature, typename F>
  friend typename std::enable_if<
      detail::timed_callable_compatible<Signature, F>::value,
      Timed<Signature>>::type
  make_timed(F &&func, const std::string &name);
};

/// 创建返回值函数的计时包装器。
/// @param func 被包装的函数指针，调用包装器时必须有效。
/// @param name 函数显示名称，复制到包装器；默认使用空名称。
/// @return 按值返回持有函数和名称的计时包装器。
template <typename R, typename... Args>
Timed<R(Args...)> make_timed(R (*func)(Args...),
                             const std::string &name = std::string()) {
  return Timed<R(Args...)>(std::function<R(Args...)>(func), name);
}

// 针对返回类型为void的函数的辅助函数
/// 创建无返回值函数的计时包装器。
/// @param func 被包装的函数指针，调用包装器时必须有效。
/// @param name 函数显示名称，复制到包装器；默认使用空名称。
/// @return 按值返回持有函数和名称的计时包装器。
template <typename... Args>
Timed<void(Args...)> make_timed(void (*func)(Args...),
                                const std::string &name = std::string()) {
  return Timed<void(Args...)>(std::function<void(Args...)>(func), name);
}

/// 按显式函数签名创建通用计时包装器，例如 make_timed<int(int)>(callable)。
/// 目标必须可复制且能适配 std::function<Signature>；不支持 move-only 目标。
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
