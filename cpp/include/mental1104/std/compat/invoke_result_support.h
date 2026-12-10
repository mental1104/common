#ifndef MENTAL1104_STD_INVOKE_RESULT_SUPPORT_H
#define MENTAL1104_STD_INVOKE_RESULT_SUPPORT_H

#include <functional>
#include <type_traits>
#include <utility>

#include "mental1104/std/environment/compiler_support.h"

namespace mental1104 {
#if !M1104_HAS_CXX17
namespace detail {
/// 先以表达式验证普通调用，避免旧 result_of 对无效调用的未定义要求。
/// @return 仅在未求值上下文中提供精确调用结果，不生成运行时代码。
template <typename F, typename... Args>
auto invoke_result_expression(
    int) -> decltype(std::declval<F>()(std::declval<Args>()...));

/// 成员指针复用标准 mem_fn 的 INVOKE 规则，包括对象、指针和引用包装。
/// @return 仅在未求值上下文中提供成员访问/调用结果。
template <typename F, typename... Args>
auto invoke_result_expression(
    long) -> decltype(std::mem_fn(std::declval<F>())(std::declval<Args>()...));

/// 无效调用保留无 type 的 SFINAE 结果。
template <typename F, typename, typename... Args>
struct legacy_invoke_result {};

/// 引用折叠保留函数、数组及 cv 参数类别，避免 result_of 函数类型的参数退化。
template <typename F, typename... Args>
struct legacy_invoke_result<F,
    decltype(void(invoke_result_expression<F, Args...>(0))), Args...>
    : std::result_of<F && (Args && ...)> {};
}  // namespace detail
#endif

/// 标准 INVOKE 结果推导；原样保留 F/Args 的 cv 与引用类别，不 decay、不指定
/// 左值调用策略。不合法的调用没有 type，适用于 SFINAE；不负责执行调用。
template <typename F, typename... Args>
struct invoke_result
#if M1104_HAS_CXX17
    : std::invoke_result<F, Args...> {
};
#else
    : detail::legacy_invoke_result<F, void, Args...> {
};
#endif

/// invoke_result 的结果类型简写；无调用结果时在替换上下文中失败。
template <typename F, typename... Args>
using invoke_result_t = typename invoke_result<F, Args...>::type;
}  // namespace mental1104

#endif  // MENTAL1104_STD_INVOKE_RESULT_SUPPORT_H
