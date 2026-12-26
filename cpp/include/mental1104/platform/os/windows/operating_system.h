#ifndef MENTAL1104_OS_WINDOWS_OPERATING_SYSTEM_H
#define MENTAL1104_OS_WINDOWS_OPERATING_SYSTEM_H
#include "mental1104/platform/os/operating_system.h"

#if M1104_OS_WINDOWS
namespace mental1104 {
namespace os {
/// windows 的无状态本机实现；默认调用方使用 os::current()，不依赖具体类型。
class WindowsOperatingSystem final
    : public OperatingSystem<WindowsOperatingSystem> {
    friend class OperatingSystem<WindowsOperatingSystem>;

public:
    WindowsOperatingSystem();
    ~WindowsOperatingSystem();

private:
    FileSnapshot do_inspect(const std::string& path) const;
    void do_rename(const std::string& source, const std::string& target,
        bool overwrite) const;
    bool do_is_cross_device(const std::error_code& error) const noexcept;
    void do_remove_entry(const std::string& path, RemovalKind kind) const;
};
}  // namespace os
}  // namespace mental1104
#endif
#endif
