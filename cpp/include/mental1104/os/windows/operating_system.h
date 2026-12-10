#ifndef MENTAL1104_OS_WINDOWS_OPERATING_SYSTEM_H
#define MENTAL1104_OS_WINDOWS_OPERATING_SYSTEM_H
#include "mental1104/os/operating_system.h"

#if M1104_OS_WINDOWS
namespace mental1104 {
namespace os {
/// windows 的无状态本机实现；默认调用方使用 os::current()，不依赖具体类型。
class WindowsOperatingSystem final
    : public OperatingSystem<WindowsOperatingSystem> {
    friend class OperatingSystem<WindowsOperatingSystem>;

public:
    /// 构造不持有文件资源的本机实现。
    WindowsOperatingSystem();
    /// 完整对象的析构在库内完成，不持有文件资源。
    ~WindowsOperatingSystem();

private:
    /// 不跟随 path 的最终重解析点，返回卷内文件身份。
    FileSnapshot do_inspect(const std::string& path) const;
    /// 按 overwrite 对 source/target 执行 Win32 命名，不自动复制跨卷数据。
    void do_rename(const std::string& source, const std::string& target,
        bool overwrite) const;
    /// 判断 error 是否为 ERROR_NOT_SAME_DEVICE。
    bool do_is_cross_device(const std::error_code& error) const noexcept;
    /// 按 kind 删除 path 单项，目录链接不跟随；目录同步沿用基类的不支持契约。
    void do_remove_entry(const std::string& path, RemovalKind kind) const;
};
}  // namespace os
}  // namespace mental1104
#endif
#endif
