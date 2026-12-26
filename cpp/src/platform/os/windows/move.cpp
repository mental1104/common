#include "platform/os/move.h"

#include "platform/os/filesystem_internal.h"

#if M1104_OS_WINDOWS
namespace mental1104 {
namespace os {
namespace detail {
std::string normalize_move_path(const std::string& path) {
    validate_path(path);
    return path;
}
void reject_descendant(const FileSnapshot&, const std::string&) {
    // 同卷后代命名交给 Win32 原子裁决；跨卷移动不启动复制。
}
void move_across_filesystems(
    const std::string& source, const std::string& target, bool) {
    throw_move_error(std::make_error_code(std::errc::operation_not_supported),
        "cross-volume move unsupported on Windows", source + " -> " + target);
}
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
