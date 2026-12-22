#pragma once

namespace mental1104 {

/// 禁止派生类的默认复制操作，为默认移动操作保留条件。
/// 派生类成员和特殊成员声明决定其最终移动能力及 noexcept 属性。
/// 与 Pinned 互斥使用，可同时继承其他业务基类；无法阻止派生类自定义复制。
struct MoveOnly {
protected:
    MoveOnly() = default;

    MoveOnly(const MoveOnly &) = delete;
    MoveOnly &operator=(const MoveOnly &) = delete;

    MoveOnly(MoveOnly &&) noexcept = default;
    MoveOnly &operator=(MoveOnly &&) noexcept = default;
};

/// 禁止派生类的默认复制和移动操作，表达对象身份应固定在原位。
/// 与 MoveOnly 互斥使用；无法阻止派生类自行实现复制或移动，
/// 也不保证外部注册、指针及对象生命周期安全。
struct Pinned {
protected:
    Pinned() = default;

    Pinned(const Pinned &) = delete;
    Pinned &operator=(const Pinned &) = delete;
    Pinned(Pinned &&) = delete;
    Pinned &operator=(Pinned &&) = delete;
};

}  // namespace mental1104
