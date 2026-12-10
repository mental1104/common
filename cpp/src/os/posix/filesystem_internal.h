#ifndef MENTAL1104_PRIVATE_POSIX_FILESYSTEM_INTERNAL_H
#define MENTAL1104_PRIVATE_POSIX_FILESYSTEM_INTERNAL_H
#include "os/filesystem_internal.h"

#if !M1104_OS_WINDOWS
#include <sys/stat.h>
#include <time.h>

#include <vector>

#include "mental1104/c_api_raii.h"

namespace mental1104 {
namespace os {
namespace detail {
namespace posix {
/// 保存本机 atime/mtime/ctime；字段映射由 Linux/macOS 实现负责。
struct FileTimes {
    timespec access;
    timespec modified;
    timespec changed;
};
/// 返回 info 的三类时间副本，不调用系统或修改元信息。
FileTimes file_times(const struct stat& info) noexcept;
/// 在构造异常前捕获 errno；operation 和 path 只用于补充诊断。
[[noreturn]] void throw_posix_error(
    const char* operation, const std::string& path);
/// 将 info 的本机模式映射成目录项类型，不访问链接目标。
EntryKind entry_kind(const struct stat& info) noexcept;
/// 已存在 path 的不跟随链接快照，缺失和其他查询错误均抛异常。
struct stat read_metadata(const std::string& path);
/// 将 info 的本机身份映射为公共快照，不泄漏 stat ABI。
FileSnapshot snapshot(const struct stat& info) noexcept;
/// 返回 path 的真实绝对路径副本，临时 C 缓冲区由 RAII 释放。
std::string real_path(const std::string& path);
/// 返回 path 父目录；仅按 POSIX 路径语法处理，不访问文件系统。
std::string parent_path(const std::string& path);
/// 完整模式比较身份、类型、权限、长度及时间；清理模式忽略自身删除造成的长度和时间变化。
enum class Verification { Complete, IdentityOnly };
/// 复核 path 与 before，mode 指定比较范围；冲突抛 device_or_resource_busy。
void verify_entry(const std::string& path, const struct stat& before,
    Verification mode = Verification::Complete);
/// 返回 path 的直接子项名，按字节排序；流在失败路径也会关闭。
std::vector<std::string> children(const std::string& path);

/// 独占的私有临时目录；析构只回收自己创建的树，不跟随链接。
class TemporaryDirectory {
public:
    /// 在可信 parent 中独占创建目录，prefix
    /// 为文件名固定前缀，不得包含路径分隔符。
    TemporaryDirectory(const std::string& parent, const std::string& prefix);
    /// 尽力回收仍拥有的目录；析构不会覆盖正在传播的异常。
    ~TemporaryDirectory() noexcept;
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    /// 返回借用的目录路径，生命周期不超过本对象。
    const std::string& path() const noexcept { return this->path_; }
    /// 移除空容器并结束所有权；失败仍由析构尽力清理。
    void remove_empty();

private:
    std::string path_;
    bool owns_directory_ = true;
};

/// 打开 source 供复制，拒绝最终链接和特殊文件，并核对 before
/// 身份；返回独占描述符。
unique_fd open_copy_source(
    const std::string& source, const struct stat& before);
/// 独占创建 0600 的 path 普通文件，返回可读写描述符；失败不覆盖已有项。
unique_fd create_private_file(const std::string& path);
/// 独占创建 0700 的 path 目录并打开，返回拥有的目录描述符。
unique_fd create_private_directory(const std::string& path);
/// 将 info 的普通权限和时间恢复到 path/fd，并同步 fd；fd
/// 为借用，链接不走此入口。
void finish_copy(const std::string& path, int fd, const struct stat& info);
/// 关闭拥有的 file，失败通过异常报告；所有权在调用点显式转移。
void close_file(unique_fd file, const std::string& path);
/// 返回 path 的链接文本，不读取链接目标。
std::string read_link(const std::string& path);
/// 将 text 创建为 path 链接，并恢复 info 的链接时间；不跟随链接，不覆盖已有项。
void create_link(
    const std::string& path, const std::string& text, const struct stat& info);
/// 将借用 input 复制到 output 并逐字节读回，expected 为原始长度；失败抛
/// system_error。
void copy_and_verify(int input, int output, std::uint64_t expected);
}  // namespace posix
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
#endif
