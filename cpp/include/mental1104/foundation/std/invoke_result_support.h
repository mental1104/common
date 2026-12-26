#ifndef MENTAL1104_STD_INVOKE_RESULT_SUPPORT_H
#define MENTAL1104_STD_INVOKE_RESULT_SUPPORT_H

#include <functional>
#include <type_traits>
#include <utility>

#include "mental1104/foundation/std/environment/compiler_support.h"

namespace mental1104 {
/// 标准 INVOKE 结果推导；原样保留 F/Args 的 cv 与引用类别，不 decay、不指定
/// 左值调用策略。不合法的调用没有 type，适用于 SFINAE；不负责执行调用。
template <typename F, typename... Args>
struct invoke_result : std::invoke_result<F, Args...> {};

/// invoke_result 的结果类型简写；无调用结果时在替换上下文中失败。
template <typename F, typename... Args>
using invoke_result_t = typename invoke_result<F, Args...>::type;
}  // namespace mental1104

#endif  // MENTAL1104_STD_INVOKE_RESULT_SUPPORT_H
