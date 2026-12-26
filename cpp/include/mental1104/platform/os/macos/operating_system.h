#ifndef MENTAL1104_OS_MACOS_OPERATING_SYSTEM_H
#define MENTAL1104_OS_MACOS_OPERATING_SYSTEM_H
#include "mental1104/platform/os/posix/operating_system.h"

#if M1104_OS_MACOS
namespace mental1104 {
namespace os {
/// macos 的无状态本机实现；默认调用方使用 os::current()，不依赖具体类型。
class MacOSOperatingSystem final
    : public PosixOperatingSystem<MacOSOperatingSystem> {
    friend class PosixOperatingSystem<MacOSOperatingSystem>;

public:
    MacOSOperatingSystem();
    ~MacOSOperatingSystem();

private:
    void do_rename_no_replace(
        const std::string& source, const std::string& target) const;
};
}  // namespace os
}  // namespace mental1104
#endif
#endif
