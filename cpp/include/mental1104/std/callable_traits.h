#ifndef MENTAL1104_STD_CALLABLE_TRAITS_H
#define MENTAL1104_STD_CALLABLE_TRAITS_H

#include <functional>
#include <type_traits>
#include <utility>

#include "mental1104/std/compat/invoke_result_support.h"

namespace mental1104 {
namespace detail {
/// C++11 的替换检测容器，避免要求 C++17 的 std::void_t。
template <typename...>
struct callable_void {
    using type = void;
};

/// 用所指类型的指针转换检测直接引用关系，保留 void/函数类型的合法查询。
template <typename T>
using referent_pointer_t =
    typename std::add_pointer<typename std::remove_reference<T>::type>::type;

/// 无唯一签名的类型没有 type；不枚举重载、泛型或引用限定调用运算符。
template <typename T, typename = void>
struct callable_signature_impl {};

/// 提取普通函数签名。
template <typename R, typename... Args>
struct callable_signature_impl<R(Args...), void> {
    using type = R(Args...);
};

/// 函数指针归一化为函数签名。
template <typename R, typename... Args>
struct callable_signature_impl<R (*)(Args...), void>
    : callable_signature_impl<R(Args...)> {};

/// 成员函数指针提取参数与返回值；不将隐式对象参数放入签名。
template <typename C, typename R, typename... Args>
struct callable_signature_impl<R (C::*)(Args...), void>
    : callable_signature_impl<R(Args...)> {};

/// const 成员函数同样归一化为普通函数签名。
template <typename C, typename R, typename... Args>
struct callable_signature_impl<R (C::*)(Args...) const, void>
    : callable_signature_impl<R(Args...)> {};

#if M1104_HAS_CXX17
/// noexcept 成为类型一部分后仍归一化为 std::function 可使用的普通签名。
template <typename R, typename... Args>
struct callable_signature_impl<R(Args...) noexcept, void>
    : callable_signature_impl<R(Args...)> {};
/// noexcept 函数指针不丢失参数及返回类型。
template <typename R, typename... Args>
struct callable_signature_impl<R (*)(Args...) noexcept, void>
    : callable_signature_impl<R(Args...)> {};
/// 支持 noexcept 的可修改状态调用运算符。
template <typename C, typename R, typename... Args>
struct callable_signature_impl<R (C::*)(Args...) noexcept, void>
    : callable_signature_impl<R(Args...)> {};
/// 支持 const noexcept 调用运算符。
template <typename C, typename R, typename... Args>
struct callable_signature_impl<R (C::*)(Args...) const noexcept, void>
    : callable_signature_impl<R(Args...)> {};
#endif

/// 唯一非模板 operator() 的对象复用成员函数指针分析；不规定实际调用类别。
template <typename T>
struct callable_signature_impl<T,
    typename callable_void<decltype(&T::operator())>::type>
    : callable_signature_impl<decltype(&T::operator())> {};
}  // namespace detail

/// 提取函数、函数指针及单一普通/const operator() 的规范签名；支持 noexcept，
/// 但规范签名不承诺 noexcept。cv/ref 输入被归一化；重载、泛型和引用限定
/// operator() 不在自动推导范围，无 type。该分析不要求目标可复制或非空。
template <typename T>
struct callable_signature
    : detail::callable_signature_impl<typename std::decay<T>::type> {};

/// 唯一可推导签名的简写，无唯一签名时替换失败。
template <typename T>
using callable_signature_t = typename callable_signature<T>::type;

/// 保守检测 From 引用到 To 引用的直接绑定，保留 cv/派生到基类转换。
/// 指针兼容性排除数值及用户定义转换产生的临时对象；即使用户定义转换
/// 实际返回稳定引用也会被拒绝。不检测原始引用自身是否已经悬空。
template <typename From, typename To>
struct is_safe_reference_conversion
    : std::integral_constant<bool,
          std::is_reference<From>::value && std::is_reference<To>::value &&
              std::is_convertible<From, To>::value &&
              std::is_convertible<detail::referent_pointer_t<From>,
                  detail::referent_pointer_t<To>>::value> {};

/// 普通值遵循隐式转换，void 可丢弃结果，引用结果要求安全直接绑定。
/// 不限制产生 Actual 的对象如何存储、调用或是否可以复制。
template <typename Actual, typename Expected>
struct is_return_compatible
    : std::integral_constant<bool,
          std::is_void<Expected>::value ||
              (!std::is_reference<Expected>::value &&
                  std::is_convertible<Actual, Expected>::value) ||
              is_safe_reference_conversion<Actual, Expected>::value> {};

namespace detail {
/// 无效调用没有兼容的返回值。
template <typename R, typename F, typename, typename... Args>
struct callable_return_check : std::false_type {};

/// 以调用方提供的精确 F/Args 类别检测返回值；不添加 decay 或左值引用。
template <typename R, typename F, typename... Args>
struct callable_return_check<R, F,
    typename callable_void<invoke_result_t<F, Args...>>::type, Args...>
    : is_return_compatible<invoke_result_t<F, Args...>, R> {};
}  // namespace detail

/// 检测一次指定调用是否存在且结果可安全适配 R。不要求可复制；nullptr 等
/// 不可调用类型为 false，空目标是否允许构造由具体组件决定。
template <typename R, typename F, typename... Args>
struct is_callable_return_compatible
    : detail::callable_return_check<R, F, void, Args...> {};

/// 检测标准 std::function 的存储/构造能力，而非引用生命周期安全性。
/// 主模板拒绝非普通函数签名，避免对不完整 std::function 特化查询构造性。
template <typename Signature, typename F>
struct is_std_function_constructible : std::false_type {};

/// std::function 自身要求可复制目标；此限制不传播到其他通用类型分析。
/// nullptr 的构造结果按标准为空；是否允许空目标及选择何种调用类别属于
/// 组件策略。C++23 前还必须另行组合返回值约束以避免引用悬空。
template <typename R, typename... Args, typename F>
struct is_std_function_constructible<R(Args...), F>
    : std::integral_constant<bool,
          std::is_copy_constructible<typename std::decay<F>::type>::value &&
              std::is_constructible<typename std::decay<F>::type,
                  F &&>::value &&
              std::is_constructible<std::function<R(Args...)>, F &&>::value> {};
}  // namespace mental1104

#endif  // MENTAL1104_STD_CALLABLE_TRAITS_H
