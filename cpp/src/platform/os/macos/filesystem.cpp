#include "mental1104/platform/os/macos/operating_system.h"
#if M1104_OS_MACOS
#include <cerrno>
#include <cstdio>

#include "platform/os/posix/filesystem_internal.h"

namespace mental1104 {
namespace os {
MacOSOperatingSystem::MacOSOperatingSystem() = default;
MacOSOperatingSystem::~MacOSOperatingSystem() = default;
void MacOSOperatingSystem::do_rename_no_replace(
    const std::string& source, const std::string& target) const {
    if (::renamex_np(source.c_str(), target.c_str(), RENAME_EXCL) == 0) return;
    const int code = errno;
    detail::throw_filesystem_error(
        std::error_code(code, std::generic_category()), "atomic rename failed",
        source + " -> " + target);
}
namespace detail {
namespace posix {
FileTimes file_times(const struct stat& info) noexcept {
    return {info.st_atimespec, info.st_mtimespec, info.st_ctimespec};
}
}  // namespace posix
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
