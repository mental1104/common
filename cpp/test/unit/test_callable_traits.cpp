#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <utility>

#include "mental1104/std/callable_traits.h"

/// 最小用法：推导签名，分别检查返回安全性和标准存储能力，再创建函数包装。
TEST(CallableTraitsTest, MinimalCompleteUsage) {
    int target = 7;
    /// @return 借用 target，调用方保证其存活。
    auto callable = [&target]() -> int & { return target; };
    using Signature = mental1104::callable_signature_t<decltype(callable)>;
    static_assert(std::is_same<Signature, int &()>::value, "Deduced signature");
    static_assert(mental1104::is_callable_return_compatible<const int &,
                      decltype(callable) &>::value,
        "Safe const reference adaptation");
    static_assert(mental1104::is_std_function_constructible<Signature,
                      decltype(callable) &>::value,
        "Copyable target can be stored");
    std::function<Signature> function(callable);
    EXPECT_EQ(&function(), &target);
}

namespace {
/// 重载签名无法唯一自动推导。
struct Overloaded {
    /// @param value 输入整数。
    /// @return 原值。
    int operator()(int value) const { return value; }
    /// @param value 输入小数。
    /// @return 原值。
    double operator()(double value) const { return value; }
};
/// 不可复制且只能右值调用的目标，通用结果分析仍然可用。
struct RvalueOnly {
    std::unique_ptr<int> state;
    /// @param value 输入整数。
    /// @return 原值。
    int operator()(int value) && { return value; }
};
/// 签名含 noexcept 的只读调用运算符。
struct NoexceptConst {
    /// @param value 输入整数。
    /// @return 原值。
    int operator()(int value) const noexcept { return value; }
};
/// 签名含 noexcept 的可修改状态调用运算符。
struct NoexceptMutable {
    /// @param value 输入整数。
    /// @return 原值。
    int operator()(int value) noexcept { return value; }
};
/// 基类及派生类用于安全引用转换分析。
struct Base {};
/// 公开继承允许直接绑定基类引用。
struct Derived : Base {};
/// 用户转换即使可能返回稳定引用，也不在保守安全策略的证明范围。
struct ReferenceProxy {
    /// @return 外部引用；只作类型分析，不执行此声明。
    operator int &() const;
};
/// 检查无唯一签名时的 SFINAE。
template <typename T, typename = void>
struct HasSignature : std::false_type {};
/// 可以取得 type 时选择此特化。
template <typename T>
struct HasSignature<T,
    decltype(void(std::declval<mental1104::callable_signature_t<T> *>()))>
    : std::true_type {};
}  // namespace

/// 函数、指针、const/普通成员函数和 noexcept 签名归一化。
TEST(CallableTraitsTest, SignatureNormalization) {
    static_assert(std::is_same<mental1104::callable_signature_t<int (&)(int)>,
                      int(int)>::value,
        "Function references normalize to function signatures");
    static_assert(std::is_same<mental1104::callable_signature_t<NoexceptConst>,
                      int(int)>::value,
        "Const noexcept operator is supported");
    static_assert(
        std::is_same<mental1104::callable_signature_t<NoexceptMutable>,
            int(int)>::value,
        "Mutable noexcept operator is supported");
    static_assert(std::is_same<mental1104::callable_signature_t<
                                   decltype(&NoexceptConst::operator())>,
                      int(int)>::value,
        "Member function pointers normalize");
    static_assert(
        std::is_same<mental1104::callable_signature_t<std::function<void(int)>>,
            void(int)>::value,
        "std::function has a unique signature");
#if M1104_HAS_CXX17
    static_assert(
        std::is_same<mental1104::callable_signature_t<int (*)(int) noexcept>,
            int(int)>::value,
        "Noexcept function pointers normalize");
    static_assert(
        std::is_same<mental1104::callable_signature_t<int(int) noexcept>,
            int(int)>::value,
        "Noexcept function types normalize");
#endif
    static_assert(!HasSignature<Overloaded>::value,
        "Overloads require explicit signatures");
    static_assert(!HasSignature<RvalueOnly>::value,
        "Ref-qualified operators are outside inference scope");
    EXPECT_FALSE(HasSignature<int>::value);
}

/// 返回约束保留稳定引用，拒绝值到引用、临时转换及用户定义转换。
TEST(CallableTraitsTest, ReferenceAndValueReturnCompatibility) {
    static_assert(mental1104::is_safe_reference_conversion<Derived &,
                      const Base &>::value,
        "Derived to const base is safe");
    static_assert(
        mental1104::is_safe_reference_conversion<Derived &&, Base &&>::value,
        "Rvalue reference conversion is safe");
    static_assert(
        !mental1104::is_safe_reference_conversion<int, const int &>::value,
        "Values cannot become persistent references");
    static_assert(
        !mental1104::is_safe_reference_conversion<int &, const double &>::value,
        "Numeric conversions can create temporaries");
    static_assert(!mental1104::is_safe_reference_conversion<ReferenceProxy &,
                      int &>::value,
        "User conversions are conservatively rejected");
    static_assert(
        !mental1104::is_safe_reference_conversion<const int &, int &>::value,
        "Const cannot be removed");
    static_assert(mental1104::is_return_compatible<int, double>::value,
        "Value conversion");
    static_assert(mental1104::is_return_compatible<int, void>::value,
        "Void can discard results");
    static_assert(!mental1104::is_return_compatible<void, int>::value,
        "Void cannot produce a value");
    EXPECT_TRUE((mental1104::is_return_compatible<std::unique_ptr<int>,
        std::unique_ptr<int>>::value));
}

/// 类型分析不强制左值调用、复制或允许空目标；存储能力与调用能力分别查询。
TEST(CallableTraitsTest, SeparatesAnalysisFromStorageAndEmptyPolicy) {
    static_assert(
        !mental1104::is_callable_return_compatible<int, int (*)(), void>::value,
        "A void argument is not an empty argument list");
    static_assert(mental1104::is_callable_return_compatible<int, RvalueOnly &&,
                      int>::value,
        "Move-only rvalue callable can be analyzed");
    static_assert(!mental1104::is_callable_return_compatible<int, RvalueOnly &,
                      int>::value,
        "The caller selects the invocation category");
    static_assert(
        !mental1104::is_std_function_constructible<int(int), RvalueOnly>::value,
        "std::function itself requires copying");
    static_assert(
        mental1104::is_std_function_constructible<int(), std::nullptr_t>::value,
        "Standard storage can represent an empty target");
    static_assert(
        !mental1104::is_callable_return_compatible<int, std::nullptr_t>::value,
        "An empty marker is not callable");
    static_assert(
        !mental1104::is_std_function_constructible<int, NoexceptConst>::value,
        "A non-function signature is rejected without hard errors");
    static_assert(!mental1104::is_callable_return_compatible<const int &,
                      int (*)()>::value,
        "Unsafe reference results must be rejected on every standard");
    EXPECT_TRUE((mental1104::is_callable_return_compatible<void,
        NoexceptConst &, int>::value));
}
