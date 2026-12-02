#include <gtest/gtest.h>

#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "mental1104/semantic.h"

namespace {

/// 提供独立业务状态，验证语义基类可与其他基类共同使用。
struct BusinessState {
    int id = 0;
};

/// 无需声明特殊成员，通过多重继承约束独占资源的默认复制与移动。
struct Resource : BusinessState, mental1104::MoveOnly {
    std::unique_ptr<int> value;
};

/// 成员均可复制，确保禁复制来自 MoveOnly 而非资源成员的限制。
struct TextState : BusinessState, mental1104::MoveOnly {
    std::string name;
};

/// 在原位保存业务状态，派生类不重复声明删除的特殊成员。
struct FixedState : BusinessState, mental1104::Pinned {
    std::string name;
};

/// 成员本身不能移动时，MoveOnly 也无法赋予派生类移动能力。
struct LockedResource : mental1104::MoveOnly {
    std::mutex mutex;
};

/// 通过类型 traits 检查可能抛异常的成员移动，不实际抛出异常。
struct ThrowingMove {
    /// 创建无状态测试成员。
    ThrowingMove() = default;
    /// 移动构造允许抛异常，以检验派生类的异常规格推导。
    ThrowingMove(ThrowingMove &&) noexcept(false) {}
    /// 移动赋值允许抛异常，返回当前测试成员且不修改状态。
    ThrowingMove &operator=(ThrowingMove &&) noexcept(false) { return *this; }
};

/// 基类的 noexcept 不得掩盖成员移动可能抛异常的事实。
struct PotentiallyThrowingResource : mental1104::MoveOnly {
    ThrowingMove value;
};

}  // namespace

/// 最小完整用法：转移独占资源，在最终位置使用固定对象并自动释放资源。
TEST(Semantics, MinimalUsage) {
    Resource source;
    source.id = 7;
    source.value.reset(new int(42));
    const int *const original = source.value.get();

    // 移动派生类时同时处理业务基类与资源成员，无需手写移动函数。
    Resource destination(std::move(source));
    ASSERT_NE(destination.value, nullptr);
    EXPECT_EQ(destination.value.get(), original);
    EXPECT_EQ(*destination.value, 42);
    EXPECT_EQ(destination.id, 7);
    EXPECT_EQ(source.value, nullptr);

    // Pinned 对象在作用域内直接使用，生命周期结束时正常析构。
    FixedState fixed;
    fixed.id = 9;
    fixed.name = "registered";
    EXPECT_EQ(fixed.id, 9);
    EXPECT_EQ(fixed.name, "registered");
}

/// 同时验证构造和赋值的契约，避免只检查某一个特殊成员。
TEST(Semantics, DerivedOperationContracts) {
    EXPECT_FALSE(std::is_copy_constructible<TextState>::value);
    EXPECT_FALSE(std::is_copy_assignable<TextState>::value);
    EXPECT_TRUE(std::is_move_constructible<TextState>::value);
    EXPECT_TRUE(std::is_move_assignable<TextState>::value);
    EXPECT_FALSE(std::is_copy_constructible<Resource>::value);
    EXPECT_FALSE(std::is_copy_assignable<Resource>::value);
    EXPECT_TRUE(std::is_move_constructible<Resource>::value);
    EXPECT_TRUE(std::is_move_assignable<Resource>::value);
    EXPECT_TRUE(std::is_nothrow_move_constructible<Resource>::value);
    EXPECT_TRUE(std::is_nothrow_move_assignable<Resource>::value);

    EXPECT_FALSE(std::is_copy_constructible<FixedState>::value);
    EXPECT_FALSE(std::is_copy_assignable<FixedState>::value);
    EXPECT_FALSE(std::is_move_constructible<FixedState>::value);
    EXPECT_FALSE(std::is_move_assignable<FixedState>::value);
}

/// 移动赋值接管源资源，原目标资源按 unique_ptr 的所有权规则释放。
TEST(Semantics, MoveAssignmentTransfersOwnership) {
    Resource source;
    source.id = 7;
    source.value.reset(new int(42));
    const int *const original = source.value.get();
    Resource destination;
    destination.value.reset(new int(99));

    destination = std::move(source);
    ASSERT_NE(destination.value, nullptr);
    EXPECT_EQ(destination.value.get(), original);
    EXPECT_EQ(*destination.value, 42);
    EXPECT_EQ(destination.id, 7);
    EXPECT_EQ(source.value, nullptr);
}

/// 显式触发容器扩容，确认资源经元素移动后仍由新元素持有。
TEST(Semantics, VectorRelocationPreservesOwnership) {
    std::vector<Resource> resources(1);
    resources.front().id = 7;
    resources.front().value.reset(new int(42));
    const int *const original = resources.front().value.get();

    resources.reserve(resources.capacity() + 1);
    ASSERT_EQ(resources.size(), 1u);
    EXPECT_EQ(resources.front().value.get(), original);
    EXPECT_EQ(*resources.front().value, 42);
    EXPECT_EQ(resources.front().id, 7);
}

/// 固定对象可由可移动的拥有者管理，移动拥有者不会改变对象地址。
TEST(Semantics, PinnedOwnerCanMoveWithoutRelocatingObject) {
    std::unique_ptr<FixedState> owner(new FixedState);
    owner->name = "registered";
    const FixedState *const original = owner.get();

    std::unique_ptr<FixedState> destination(std::move(owner));
    EXPECT_EQ(owner, nullptr);
    ASSERT_EQ(destination.get(), original);
    EXPECT_EQ(destination->name, "registered");
}

/// 语义基类只保留移动条件，最终能力和异常规格仍由成员决定。
TEST(Semantics, MembersDetermineMoveAvailabilityAndExceptions) {
    EXPECT_FALSE(std::is_copy_constructible<LockedResource>::value);
    EXPECT_FALSE(std::is_copy_assignable<LockedResource>::value);
    EXPECT_FALSE(std::is_move_constructible<LockedResource>::value);
    EXPECT_FALSE(std::is_move_assignable<LockedResource>::value);
    EXPECT_TRUE(std::is_move_constructible<PotentiallyThrowingResource>::value);
    EXPECT_TRUE(std::is_move_assignable<PotentiallyThrowingResource>::value);
    EXPECT_FALSE(
        std::is_nothrow_move_constructible<PotentiallyThrowingResource>::value);
    EXPECT_FALSE(
        std::is_nothrow_move_assignable<PotentiallyThrowingResource>::value);
}

/// 语义基类仅用于继承，不提供可单独构造的公共对象。
TEST(Semantics, SemanticBasesCannotBeConstructedDirectly) {
    EXPECT_FALSE(std::is_default_constructible<mental1104::MoveOnly>::value);
    EXPECT_FALSE(std::is_default_constructible<mental1104::Pinned>::value);
}
