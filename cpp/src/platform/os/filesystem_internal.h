#ifndef MENTAL1104_PRIVATE_OS_FILESYSTEM_INTERNAL_H
#define MENTAL1104_PRIVATE_OS_FILESYSTEM_INTERNAL_H
#include <string>
#include <system_error>

#include "mental1104/foundation/std/environment/platform_support.h"
#include "mental1104/platform/os/filesystem.h"

namespace mental1104 {
namespace os {
namespace detail {
void validate_path(const std::string& path);

[[noreturn]] void throw_filesystem_error(const std::error_code& error,
    const std::string& operation, const std::string& path);
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
