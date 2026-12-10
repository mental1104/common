#include "mental1104/timed.h"

#include <iomanip>
#include <iostream>

namespace mental1104 {
namespace detail {

/// 输出进入消息；这是计时器的用户可见输出，不转成日志等级消息。
/// @param name 当前调用期间有效的显示名称。
void print_timed_enter(const std::string &name) {
  std::cout << "Entering " << name << '\n';
}

/// 兼容旧已编译调用方：标签已包含名称和 with 前缀，不重新解释或拼接。
/// @param label 名称与 with 前缀，不保存引用。
/// @param seconds 执行耗时，单位为秒。
void print_timed_exit(const std::string &label, double seconds) {
  std::cout << "Exiting " << label << std::fixed << std::setprecision(10)
            << seconds << " seconds" << std::endl;
}

/// 在已编译核心统一拼接退出标签，沿用旧接口的精度与刷新行为。
/// @param name 原始函数名称，空名称时省略名称及其后分隔空格，不保存引用。
/// @param seconds 执行耗时，单位为秒。
void print_timed_exit_for_name(const std::string &name, double seconds) {
  print_timed_exit(name.empty() ? "with " : name + " with ", seconds);
}

} // namespace detail
} // namespace mental1104
