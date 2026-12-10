#ifndef MENTAL1104_PRIVATE_OS_FILESYSTEM_INTERNAL_H
#define MENTAL1104_PRIVATE_OS_FILESYSTEM_INTERNAL_H
#include <string>
#include <system_error>

#include "mental1104/std/environment/platform_support.h"
#include "mental1104/os/filesystem.h"

namespace mental1104 {
namespace os {
namespace detail {
/// 拒绝空或含 NUL 的 path，其他路径规则交由本机系统解释。
void validate_path(const std::string& path);

/// 在构造诊断文本前捕获的 error 原因保持不变；operation 为步骤，path
/// 为相关路径。
[[noreturn]] void throw_filesystem_error(const std::error_code& error,
    const std::string& operation, const std::string& path);
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
