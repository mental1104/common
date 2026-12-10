#ifndef __MENTAL1104_TIMED
#define __MENTAL1104_TIMED

#include <chrono>
#include <functional>
#include <string>
#include <typeinfo>
#include <utility>

namespace mental1104 {
/// 主模板声明；函数类型的包装由下方偏特化实现。
template <typename T> class Timed;

namespace detail {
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
  /// 执行被包装函数并在正常返回时输出耗时，异常继续传播。
  /// @param args 按声明类型接收参数；值参数向被包装函数移动，引用保留原引用类别。
  /// @return 被包装函数返回的值。
  R operator()(Args... args) {
    detail::print_timed_enter(this->name);
    auto start = std::chrono::high_resolution_clock::now();
    R result = func(std::forward<Args>(args)...);
    auto end = std::chrono::high_resolution_clock::now();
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
};

// 针对返回类型为void的函数进行部分特化
/// 包装无返回值的函数；模板负责调用，库负责计时消息输出。
template <typename... Args> class Timed<void(Args...)> {
public:
  /// 执行被包装函数并在正常返回时输出耗时，异常继续传播。
  /// @param args 按声明类型接收参数；值参数向被包装函数移动，引用保留原引用类别。
  void operator()(Args... args) {
    detail::print_timed_enter(this->name);
    auto start = std::chrono::high_resolution_clock::now();
    func(std::forward<Args>(args)...); // 不需要保存返回值
    auto end = std::chrono::high_resolution_clock::now();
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
} // namespace mental1104

#endif
