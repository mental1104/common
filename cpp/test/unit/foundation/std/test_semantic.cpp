#include <gtest/gtest.h>

#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "mental1104/foundation/std/semantic.h"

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
    ThrowingMove() = default;
    ThrowingMove(ThrowingMove &&) noexcept(false) {}
    ThrowingMove &operator=(ThrowingMove &&) noexcept(false) { return *this; }
};

/// 基类的 noexcept 不得掩盖成员移动可能抛异常的事实。
struct PotentiallyThrowingResource : mental1104::MoveOnly {
    ThrowingMove value;
};

}  // namespace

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

TEST(Semantics, PinnedOwnerCanMoveWithoutRelocatingObject) {
    std::unique_ptr<FixedState> owner(new FixedState);
    owner->name = "registered";
    const FixedState *const original = owner.get();

    std::unique_ptr<FixedState> destination(std::move(owner));
    EXPECT_EQ(owner, nullptr);
    ASSERT_EQ(destination.get(), original);
    EXPECT_EQ(destination->name, "registered");
}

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

TEST(Semantics, SemanticBasesCannotBeConstructedDirectly) {
    EXPECT_FALSE(std::is_default_constructible<mental1104::MoveOnly>::value);
    EXPECT_FALSE(std::is_default_constructible<mental1104::Pinned>::value);
}
