#include "platform/os/move.h"

#include "platform/os/filesystem_internal.h"
#if !M1104_OS_WINDOWS
#include "platform/os/posix/filesystem_internal.h"
#endif

namespace mental1104 {
namespace os {
namespace detail {
void sync_move_parent(const std::string& path) {
#if !M1104_OS_WINDOWS
    current().sync_directory(posix::parent_path(path));
#else
    unsupported_directory_sync(path);
#endif
}
void throw_move_error(const std::error_code& error,
    const std::string& operation, const std::string& path) {
    throw_filesystem_error(error, operation, path);
}
}  // namespace detail
}  // namespace os
}  // namespace mental1104
