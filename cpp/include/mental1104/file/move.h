#ifndef MENTAL1104_FILE_MOVE_H
#define MENTAL1104_FILE_MOVE_H

#include <string>
#include <system_error>

namespace mental1104 {
namespace file {

/// 移动普通文件、目录或符号链接。
/// POSIX 跨文件系统时先复制并读回校验，再发布目标和清理源。
/// @param source 源最终路径；调用方须独占源树及祖先目录，不支持并发修改。
/// @param target 目标最终路径，父目录必须存在；不会合并目录或追加源文件名。
/// @param overwrite 默认禁止覆盖；使用内核排他命名，不支持时明确报错。
/// 正常返回表示目标已就位、源已移除；POSIX
/// 额外执行目录同步，但不保证断电持久化。
/// @throws std::system_error
/// 任一阶段失败，包含阶段与路径；同路径/硬链接别名拒绝。
/// 发布前失败尽力清理临时项，源及旧目标不变；发布后失败可能已有目标或部分源残留，
/// 必须先核对两端路径，不能盲目重试；不会回滚已发布目标。
/// POSIX 跨卷保留普通 rwx 权限、mtime 与链接文本；不保证 uid/gid、ACL、xattr、
/// 稀疏布局或硬链接拓扑。跨卷不是端到端原子操作，变化检测不能代替排他访问。
/// 路径为 UTF-8（POSIX 按原始字节）；Windows 仅支持同卷，跳过不支持的目录同步。
void move_file(const std::string& source, const std::string& target,
    bool overwrite = false);

}  // namespace file
}  // namespace mental1104

#endif
