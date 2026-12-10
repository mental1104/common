#ifndef MENTAL1104_OS_POSIX_OPERATING_SYSTEM_H
#define MENTAL1104_OS_POSIX_OPERATING_SYSTEM_H
#include "mental1104/os/operating_system.h"

#if !M1104_OS_WINDOWS
namespace mental1104 {
namespace os {
namespace detail {
/// 不跟随 path 的最终链接，返回类型及身份；缺失返回空快照，其他错误抛异常。
FileSnapshot posix_inspect(const std::string& path);
/// 使用 POSIX rename 原子替换 source 到 target；失败保留原生错误码。
void posix_rename_replace(const std::string& source, const std::string& target);
/// 返回 error 是否表示 POSIX 跨文件系统错误。
bool posix_is_cross_device(const std::error_code& error) noexcept;
/// 同步 path 目录项，保留真实 fsync 错误；不刷新目录内所有文件。
void posix_sync_directory(const std::string& path);
/// 按 kind 删除 path 单项，不递归处理子项；缺失和类型错误均抛异常。
void posix_remove_entry(const std::string& path, RemovalKind kind);
}  // namespace detail

/// Linux/macOS 共用的静态实现；原生运行时操作集中在 POSIX 源文件中。
/// Derived 只实现内核排他命名，不在调用方暴露 stat 或文件描述符。
template <class Derived>
class PosixOperatingSystem : public OperatingSystem<Derived> {
    friend class OperatingSystem<Derived>;

protected:
    /// 中间层无资源，只由具体系统类构造。
    PosixOperatingSystem() = default;
    /// 禁止经中间层删除派生对象。
    ~PosixOperatingSystem() = default;
    /// 查询已校验的 path，返回不跟随最终链接的目录项快照。
    FileSnapshot do_inspect(const std::string& path) const {
        return detail::posix_inspect(path);
    }
    /// overwrite 为 true 时替换 source 到 target，否则静态分派至本机排他命名。
    void do_rename(const std::string& source, const std::string& target,
        bool overwrite) const {
        if (overwrite)
            detail::posix_rename_replace(source, target);
        else
            static_cast<const Derived&>(*this).do_rename_no_replace(
                source, target);
    }
    /// 返回 error 是否表示 POSIX EXDEV。
    bool do_is_cross_device(const std::error_code& error) const noexcept {
        return detail::posix_is_cross_device(error);
    }
    /// POSIX 提供目录同步，具体挂载点的支持情况由实际同步操作报告。
    bool do_supports_directory_sync() const noexcept { return true; }
    /// 同步已校验的 path；失败抛带原生错误码的异常。
    void do_sync_directory(const std::string& path) const {
        detail::posix_sync_directory(path);
    }
    /// 按 kind 删除已校验的 path 单项，失败抛系统异常。
    void do_remove_entry(const std::string& path, RemovalKind kind) const {
        detail::posix_remove_entry(path, kind);
    }
};
}  // namespace os
}  // namespace mental1104
#endif
#endif
