#ifndef MENTAL1104_OS_POSIX_OPERATING_SYSTEM_H
#define MENTAL1104_OS_POSIX_OPERATING_SYSTEM_H
#include "mental1104/platform/os/operating_system.h"

#if !M1104_OS_WINDOWS
namespace mental1104 {
namespace os {
namespace detail {
FileSnapshot posix_inspect(const std::string& path);
void posix_rename_replace(const std::string& source, const std::string& target);
bool posix_is_cross_device(const std::error_code& error) noexcept;
void posix_sync_directory(const std::string& path);
void posix_remove_entry(const std::string& path, RemovalKind kind);
}  // namespace detail

/// Linux/macOS 共用的静态实现；原生运行时操作集中在 POSIX 源文件中。
/// Derived 只实现内核排他命名，不在调用方暴露 stat 或文件描述符。
template <class Derived>
class PosixOperatingSystem : public OperatingSystem<Derived> {
    friend class OperatingSystem<Derived>;

protected:
    PosixOperatingSystem() = default;
    ~PosixOperatingSystem() = default;
    FileSnapshot do_inspect(const std::string& path) const {
        return detail::posix_inspect(path);
    }
    void do_rename(const std::string& source, const std::string& target,
        bool overwrite) const {
        if (overwrite)
            detail::posix_rename_replace(source, target);
        else
            static_cast<const Derived&>(*this).do_rename_no_replace(
                source, target);
    }
    bool do_is_cross_device(const std::error_code& error) const noexcept {
        return detail::posix_is_cross_device(error);
    }
    bool do_supports_directory_sync() const noexcept { return true; }
    void do_sync_directory(const std::string& path) const {
        detail::posix_sync_directory(path);
    }
    void do_remove_entry(const std::string& path, RemovalKind kind) const {
        detail::posix_remove_entry(path, kind);
    }
};
}  // namespace os
}  // namespace mental1104
#endif
#endif
