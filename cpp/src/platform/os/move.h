#ifndef MENTAL1104_PRIVATE_OS_MOVE_H
#define MENTAL1104_PRIVATE_OS_MOVE_H

#include "mental1104/platform/os/native.h"

namespace mental1104 {
namespace os {
namespace detail {
[[noreturn]] void throw_move_error(const std::error_code& error,
    const std::string& operation, const std::string& path);
std::string normalize_move_path(const std::string& path);
void reject_descendant(const FileSnapshot& source, const std::string& target);
void sync_move_parent(const std::string& path);
void move_across_filesystems(
    const std::string& source, const std::string& target, bool overwrite);
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
