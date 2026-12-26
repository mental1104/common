#include "platform/os/filesystem_internal.h"

namespace mental1104 {
namespace os {
namespace detail {
void validate_path(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos) {
        throw_filesystem_error(
            std::make_error_code(std::errc::invalid_argument),
            "invalid filesystem path", path);
    }
}
void throw_filesystem_error(const std::error_code& error,
    const std::string& operation, const std::string& path) {
    throw std::system_error(error, operation + ": " + path);
}
}  // namespace detail
}  // namespace os
}  // namespace mental1104
