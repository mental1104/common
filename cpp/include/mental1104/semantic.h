#pragma once

namespace mental1104 {

/// 禁止派生类的默认复制操作，为默认移动操作保留条件。
/// 派生类成员和特殊成员声明决定其最终移动能力及 noexcept 属性。
/// 与 Pinned 互斥使用，可同时继承其他业务基类；无法阻止派生类自定义复制。
struct MoveOnly {
protected:
    /// 仅供派生类构造无状态的语义基类。
    MoveOnly() = default;

    /// 禁止复制基类子对象，使派生类的默认复制构造不可用。
    MoveOnly(const MoveOnly &) = delete;
    /// 禁止复制赋值基类子对象，使派生类的默认复制赋值不可用。
    MoveOnly &operator=(const MoveOnly &) = delete;

    /// 无状态基类的移动不抛异常，不替派生类转移任何资源。
    MoveOnly(MoveOnly &&) noexcept = default;
    /// 移动赋值不改变基类状态，返回当前基类子对象。
    MoveOnly &operator=(MoveOnly &&) noexcept = default;
};

/// 禁止派生类的默认复制和移动操作，表达对象身份应固定在原位。
/// 与 MoveOnly 互斥使用；无法阻止派生类自行实现复制或移动，
/// 也不保证外部注册、指针及对象生命周期安全。
struct Pinned {
protected:
    /// 仅供派生类在最终位置构造无状态的语义基类。
    Pinned() = default;

    /// 禁止默认复制构造另一个身份对象。
    Pinned(const Pinned &) = delete;
    /// 禁止通过默认复制赋值覆盖身份对象。
    Pinned &operator=(const Pinned &) = delete;
    /// 禁止默认移动构造迁移身份对象。
    Pinned(Pinned &&) = delete;
    /// 禁止通过默认移动赋值迁移身份对象。
    Pinned &operator=(Pinned &&) = delete;
};

}  // namespace mental1104
