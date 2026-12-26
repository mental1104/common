#ifndef MENTAL1104_PRIVATE_POSIX_FILESYSTEM_INTERNAL_H
#define MENTAL1104_PRIVATE_POSIX_FILESYSTEM_INTERNAL_H
#include "platform/os/filesystem_internal.h"

#if !M1104_OS_WINDOWS
#include <sys/stat.h>
#include <time.h>

#include <vector>

#include "mental1104/platform/c_api/c_api_raii.h"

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
FileTimes file_times(const struct stat& info) noexcept;
[[noreturn]] void throw_posix_error(
    const char* operation, const std::string& path);
EntryKind entry_kind(const struct stat& info) noexcept;
/// 已存在 path 的不跟随链接快照，缺失和其他查询错误均抛异常。
struct stat read_metadata(const std::string& path);
FileSnapshot snapshot(const struct stat& info) noexcept;
std::string real_path(const std::string& path);
std::string parent_path(const std::string& path);
/// 完整模式比较身份、类型、权限、长度及时间；清理模式忽略自身删除造成的长度和时间变化。
enum class Verification { Complete, IdentityOnly };
void verify_entry(const std::string& path, const struct stat& before,
    Verification mode = Verification::Complete);
std::vector<std::string> children(const std::string& path);

/// 独占的私有临时目录；析构只回收自己创建的树，不跟随链接。
class TemporaryDirectory {
public:
    TemporaryDirectory(const std::string& parent, const std::string& prefix);
    ~TemporaryDirectory() noexcept;
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    const std::string& path() const noexcept { return this->path_; }
    void remove_empty();

private:
    std::string path_;
    bool owns_directory_ = true;
};

unique_fd open_copy_source(
    const std::string& source, const struct stat& before);
unique_fd create_private_file(const std::string& path);
unique_fd create_private_directory(const std::string& path);
void finish_copy(const std::string& path, int fd, const struct stat& info);
void close_file(unique_fd file, const std::string& path);
std::string read_link(const std::string& path);
void create_link(
    const std::string& path, const std::string& text, const struct stat& info);
void copy_and_verify(int input, int output, std::uint64_t expected);
}  // namespace posix
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
#endif
