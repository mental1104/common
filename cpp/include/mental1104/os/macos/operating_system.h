#ifndef MENTAL1104_OS_MACOS_OPERATING_SYSTEM_H
#define MENTAL1104_OS_MACOS_OPERATING_SYSTEM_H
#include "mental1104/os/posix/operating_system.h"

#if M1104_OS_MACOS
namespace mental1104 {
namespace os {
/// macos 的无状态本机实现；默认调用方使用 os::current()，不依赖具体类型。
class MacOSOperatingSystem final
    : public PosixOperatingSystem<MacOSOperatingSystem> {
    friend class PosixOperatingSystem<MacOSOperatingSystem>;

public:
    /// 构造不持有文件资源的本机实现。
    MacOSOperatingSystem();
    /// 完整对象的析构在库内完成，不持有文件资源。
    ~MacOSOperatingSystem();

private:
    /// 对 source/target 使用本系统的内核排他命名，失败抛带原生原因的异常。
    void do_rename_no_replace(
        const std::string& source, const std::string& target) const;
};
}  // namespace os
}  // namespace mental1104
#endif
#endif
