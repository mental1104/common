#ifndef MENTAL1104_OS_FILESYSTEM_H
#define MENTAL1104_OS_FILESYSTEM_H

#include <cstdint>

namespace mental1104 {
namespace os {
/// 不跟随最终链接的目录项类型；缺失是正常查询结果，查询失败仍抛异常。
enum class EntryKind {
    Missing,
    RegularFile,
    Directory,
    SymbolicLink,
    Unsupported
};

/// 单卷内唯一的文件身份；POSIX 使用设备/inode，Windows 使用卷序号/64 位文件
/// ID。
struct FileIdentity {
    std::uint64_t volume;
    std::uint64_t index;
};

/// 值语义目录项快照；身份不向外暴露，缺失或不支持的项不会被判断为同一文件。
class FileSnapshot {
public:
    /// 缺失路径不携带可读取的身份，也不代表一次失败的系统调用。
    FileSnapshot() noexcept : kind_(EntryKind::Missing), identity_{} {}
    /// 保存 kind 及 identity 的副本；仅由平台查询边界构造实际存在的项。
    FileSnapshot(EntryKind kind, FileIdentity identity) noexcept
        : kind_(kind), identity_(identity) {}
    /// 返回本次查询的目录项类型；Missing 表示不存在。
    EntryKind kind() const noexcept { return this->kind_; }
    /// 返回目录项是否存在，不访问文件系统。
    bool exists() const noexcept { return this->kind_ != EntryKind::Missing; }
    /// 比较 other 的实体身份；任一项缺失或不支持时均返回
    /// false，不比较文件内容。
    bool same_file_as(const FileSnapshot& other) const noexcept {
        return this->exists() && other.exists() &&
               this->kind_ != EntryKind::Unsupported &&
               other.kind_ != EntryKind::Unsupported &&
               this->identity_.volume == other.identity_.volume &&
               this->identity_.index == other.identity_.index;
    }

private:
    EntryKind kind_;
    FileIdentity identity_;
};

/// 删除时区分真实目录和非目录项；链接使用 NonDirectory，不递归删除其目标。
enum class RemovalKind { NonDirectory, Directory };

}  // namespace os
}  // namespace mental1104
#endif
