#include <gtest/gtest.h>

#include <utility>

#include "mental1104/foundation/std/invoke_result_support.h"

TEST(InvokeResultSupportTest, MinimalCompleteUsage) {
    /// @param value 输入整数。
    /// @return 输入增加一后的值。
    auto callable = [](int value) -> int { return value + 1; };
    using Result = mental1104::invoke_result_t<decltype(callable) &, int>;
    static_assert(std::is_same<Result, int>::value, "Exact result type");
    const Result result = callable(4);
    EXPECT_EQ(result, 5);
}

namespace {
/// 通过引用限定区分调用类别，证明兼容层没有强制左值调用或 decay。
struct CategoryCallable {
    int &operator()(int &value) & { return value; }
    long operator()(int &value) && { return value; }
};

/// 成员指针调用结果用于检查标准 INVOKE 语义。
struct InvokeOwner {
    int value;
};

/// 数组右值必须保持数组身份，不能退化成指针。
struct ArrayCallable {
    int operator()(int (&&value)[3]) const;
};

/// 探测无参调用不存在时是否没有 type。
template <typename F, typename = void>
struct HasResult : std::false_type {};
/// type 存在时选择此特化。
template <typename F>
struct HasResult<F,
    decltype(void(std::declval<mental1104::invoke_result_t<F>>()))>
    : std::true_type {};
}  // namespace

TEST(InvokeResultSupportTest, PreservesInvokeCategoriesAndSfinae) {
    static_assert(
        std::is_same<mental1104::invoke_result_t<int(int), int>, int>::value,
        "Raw function types must be supported");
    static_assert(
        std::is_same<mental1104::invoke_result_t<ArrayCallable, int[3]>,
            int>::value,
        "Array arguments must not decay in result deduction");
    static_assert(!HasResult<void>::value, "Void is not callable");
    static_assert(
        std::is_same<mental1104::invoke_result_t<CategoryCallable &, int &>,
            int &>::value,
        "Lvalue callable returns reference");
    static_assert(
        std::is_same<mental1104::invoke_result_t<CategoryCallable &&, int &>,
            long>::value,
        "Rvalue callable must remain an rvalue");
    static_assert(
        std::is_same<mental1104::invoke_result_t<decltype(&InvokeOwner::value),
                         const InvokeOwner &>,
            const int &>::value,
        "Member pointers follow INVOKE");
    static_assert(!HasResult<int>::value, "Invalid invocation has no type");
    EXPECT_FALSE(HasResult<CategoryCallable>::value);
}
