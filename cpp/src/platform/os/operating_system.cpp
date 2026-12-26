#include "platform/os/filesystem_internal.h"
#include "mental1104/platform/os/native.h"

namespace mental1104 {
namespace os {
namespace detail {
void unsupported_directory_sync(const std::string& path) {
    throw_filesystem_error(
        std::make_error_code(std::errc::operation_not_supported),
        "directory sync unsupported", path);
}
}  // namespace detail
const NativeOperatingSystem& current() noexcept {
    static const NativeOperatingSystem instance;
    return instance;
}
}  // namespace os
}  // namespace mental1104
