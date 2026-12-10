#ifndef MENTAL1104_PRIVATE_OS_MOVE_H
#define MENTAL1104_PRIVATE_OS_MOVE_H

#include "mental1104/os/native.h"

namespace mental1104 {
namespace os {
namespace detail {
/// 保留 error 的原生原因，operation 表示移动阶段，path 为相关路径。
[[noreturn]] void throw_move_error(const std::error_code& error,
    const std::string& operation, const std::string& path);
/// 规范化 source/target 的单个 path；拒绝不能作为移动项的路径，返回拥有的副本。
std::string normalize_move_path(const std::string& path);
/// source 为源身份，target 为目标路径；拒绝本平台能检测到的目录后代。
void reject_descendant(const FileSnapshot& source, const std::string& target);
/// 同步 path 的父目录，路径解析及能力限制由 OS 实现负责。
void sync_move_parent(const std::string& path);
/// 执行 source 到 target 的跨卷复制发布，overwrite 决定覆盖。不支持的平台抛
/// operation_not_supported，不启动未经核验的隐式复制。
void move_across_filesystems(
    const std::string& source, const std::string& target, bool overwrite);
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
