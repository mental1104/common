#include "mental1104/platform/os/linux/operating_system.h"
#if M1104_OS_LINUX
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>

#include "platform/os/posix/filesystem_internal.h"

namespace mental1104 {
namespace os {
LinuxOperatingSystem::LinuxOperatingSystem() = default;
LinuxOperatingSystem::~LinuxOperatingSystem() = default;
void LinuxOperatingSystem::do_rename_no_replace(
    const std::string& source, const std::string& target) const {
#if defined(SYS_renameat2)
    constexpr unsigned int rename_no_replace = 1;
    if (::syscall(SYS_renameat2, AT_FDCWD, source.c_str(), AT_FDCWD,
            target.c_str(), rename_no_replace) == 0)
        return;
    const int code = errno;
    detail::throw_filesystem_error(
        std::error_code(code, std::generic_category()), "atomic rename failed",
        source + " -> " + target);
#else
    detail::throw_filesystem_error(
        std::make_error_code(std::errc::operation_not_supported),
        "atomic no-replace rename unavailable", source + " -> " + target);
#endif
}
namespace detail {
namespace posix {
FileTimes file_times(const struct stat& info) noexcept {
    return {info.st_atim, info.st_mtim, info.st_ctim};
}
}  // namespace posix
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
