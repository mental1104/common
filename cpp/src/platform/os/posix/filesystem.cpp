#include "mental1104/platform/os/posix/operating_system.h"
#include "platform/os/posix/filesystem_internal.h"

#if !M1104_OS_WINDOWS
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace mental1104 {
namespace os {
namespace detail {
namespace posix {
[[noreturn]] void throw_posix_error(
    const char* operation, const std::string& path) {
    const int code = errno;
    throw_filesystem_error(
        std::error_code(code, std::generic_category()), operation, path);
}

[[noreturn]] void throw_data_error(int code, const char* operation) {
    throw std::system_error(code, std::generic_category(), operation);
}

EntryKind entry_kind(const struct stat& info) noexcept {
    if (S_ISREG(info.st_mode)) return EntryKind::RegularFile;
    if (S_ISDIR(info.st_mode)) return EntryKind::Directory;
    if (S_ISLNK(info.st_mode)) return EntryKind::SymbolicLink;
    return EntryKind::Unsupported;
}

FileSnapshot snapshot(const struct stat& info) noexcept {
    return FileSnapshot(
        entry_kind(info), FileIdentity{static_cast<std::uint64_t>(info.st_dev),
                              static_cast<std::uint64_t>(info.st_ino)});
}

struct stat read_metadata(const std::string& path) {
    struct stat info {};
    if (::lstat(path.c_str(), &info) != 0)
        throw_posix_error("read source metadata", path);
    return info;
}

bool same_snapshot_identity(
    const struct stat& before, const struct stat& after) noexcept {
    return before.st_dev == after.st_dev && before.st_ino == after.st_ino &&
           before.st_mode == after.st_mode;
}

void verify_entry(
    const std::string& path, const struct stat& before, Verification mode) {
    const struct stat after = read_metadata(path);
    const FileTimes first = file_times(before), second = file_times(after);
    const bool same_times = first.modified.tv_sec == second.modified.tv_sec &&
                            first.modified.tv_nsec == second.modified.tv_nsec &&
                            first.changed.tv_sec == second.changed.tv_sec &&
                            first.changed.tv_nsec == second.changed.tv_nsec;
    if (!same_snapshot_identity(before, after) ||
        (mode == Verification::Complete &&
            (before.st_size != after.st_size || !same_times))) {
        throw_filesystem_error(
            std::make_error_code(std::errc::device_or_resource_busy),
            "directory entry changed", path);
    }
}

std::vector<std::string> children(const std::string& path) {
    DIR* raw = ::opendir(path.c_str());
    if (!raw) throw_posix_error("open directory", path);
    const auto guard = make_scope_exit([raw]() { ::closedir(raw); });
    std::vector<std::string> names;
    for (;;) {
        errno = 0;
        const dirent* item = ::readdir(raw);
        if (!item) {
            if (errno != 0) throw_posix_error("read directory", path);
            break;
        }
        const std::string name(item->d_name);
        if (name != "." && name != "..") names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

void discard_staging_tree(const std::string& path) noexcept {
    try {
        const struct stat info = read_metadata(path);
        if (S_ISDIR(info.st_mode)) {
            ::chmod(path.c_str(), 0700);
            for (const auto& name : children(path))
                discard_staging_tree(path + "/" + name);
            ::rmdir(path.c_str());
        } else {
            ::unlink(path.c_str());
        }
    } catch (...) { /* 清理仅限本对象拥有的私有目录，不能覆盖正在传播的异常。 */
    }
}

std::size_t read_block(int fd, char* data, std::size_t size) {
    std::size_t count = 0;
    while (count < size) {
        const ssize_t n = ::read(fd, data + count, size - count);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) throw_data_error(errno, "read source");
        if (n == 0) break;
        count += static_cast<std::size_t>(n);
    }
    return count;
}

void write_all(int fd, const char* data, std::size_t size) {
    while (size) {
        const ssize_t n = ::write(fd, data, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0)
            throw_data_error(n == 0 ? EIO : errno, "write temporary file");
        data += n;
        size -= static_cast<std::size_t>(n);
    }
}

void restore_times(const std::string& target, const struct stat& info) {
    const FileTimes value = file_times(info);
    const timespec times[] = {value.access, value.modified};
    if (::utimensat(AT_FDCWD, target.c_str(), times,
            S_ISLNK(info.st_mode) ? AT_SYMLINK_NOFOLLOW : 0) != 0) {
        throw_posix_error("restore modification time", target);
    }
}

void copy_and_verify(int input, int output, std::uint64_t expected) {
    std::array<char, 65536> a;
    std::array<char, 65536> b;
    std::uint64_t total = 0;
    for (;;) {
        const std::size_t n = read_block(input, a.data(), a.size());
        if (!n) break;
        write_all(output, a.data(), n);
        total += n;
    }
    if (total != expected)
        throw_data_error(EIO, "copy size verification failed");
    if (::lseek(input, 0, SEEK_SET) < 0 || ::lseek(output, 0, SEEK_SET) < 0)
        throw_data_error(errno, "seek verification");
    for (;;) {
        const std::size_t n = read_block(input, a.data(), a.size());
        const std::size_t m = read_block(output, b.data(), b.size());
        if (n != m || std::memcmp(a.data(), b.data(), n))
            throw_data_error(EIO, "copy readback verification failed");
        if (!n) break;
    }
}

TemporaryDirectory::TemporaryDirectory(
    const std::string& parent, const std::string& prefix)
    : path_(parent + "/" + prefix + "XXXXXX") {
    if (!::mkdtemp(&this->path_[0]))
        throw_posix_error("create private directory", parent);
}
TemporaryDirectory::~TemporaryDirectory() noexcept {
    if (this->owns_directory_) discard_staging_tree(this->path_);
}
void TemporaryDirectory::remove_empty() {
    if (::rmdir(this->path_.c_str()) != 0)
        throw_posix_error("remove private directory", this->path_);
    this->owns_directory_ = false;
}

std::string parent_path(const std::string& path) {
    const std::size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? "."
                                    : (pos == 0 ? "/" : path.substr(0, pos));
}
std::string real_path(const std::string& path) {
    std::unique_ptr<char, decltype(&std::free)> resolved(
        ::realpath(path.c_str(), nullptr), &std::free);
    if (!resolved) throw_posix_error("resolve directory path", path);
    return std::string(resolved.get());
}
unique_fd open_copy_source(
    const std::string& source, const struct stat& before) {
    unique_fd input(
        ::open(source.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (!input) throw_posix_error("open source", source);
    struct stat opened {};
    if (::fstat(input.get(), &opened) != 0)
        throw_posix_error("stat open file", source);
    if (!same_snapshot_identity(before, opened)) {
        throw_filesystem_error(
            std::make_error_code(std::errc::device_or_resource_busy),
            "file changed before reading", source);
    }
    return input;
}
unique_fd create_private_file(const std::string& path) {
    unique_fd output(
        ::open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
    if (!output) throw_posix_error("create private file", path);
    return output;
}
unique_fd create_private_directory(const std::string& path) {
    if (::mkdir(path.c_str(), 0700) != 0)
        throw_posix_error("create private directory", path);
    unique_fd directory(
        ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!directory) throw_posix_error("open private directory", path);
    return directory;
}
void finish_copy(const std::string& path, int fd, const struct stat& info) {
    if (::fchmod(fd, info.st_mode & 0777) != 0)
        throw_posix_error("restore permissions", path);
    restore_times(path, info);
    if (::fsync(fd) != 0) throw_posix_error("sync file contents", path);
}
void close_file(unique_fd file, const std::string& path) {
    if (::close(file.release()) != 0) throw_posix_error("close file", path);
}
std::string read_link(const std::string& path) {
    std::vector<char> text(256);
    for (;;) {
        const ssize_t count =
            ::readlink(path.c_str(), text.data(), text.size());
        if (count < 0) throw_posix_error("read symbolic link", path);
        if (static_cast<std::size_t>(count) < text.size())
            return std::string(text.data(), static_cast<std::size_t>(count));
        text.resize(text.size() * 2);
    }
}
void create_link(
    const std::string& path, const std::string& text, const struct stat& info) {
    if (::symlink(text.c_str(), path.c_str()) != 0)
        throw_posix_error("create symbolic link", path);
    restore_times(path, info);
}

}  // namespace posix
}  // namespace detail

namespace detail {
FileSnapshot posix_inspect(const std::string& path) {
    struct stat info {};
    if (::lstat(path.c_str(), &info) == 0) return detail::posix::snapshot(info);
    if (errno == ENOENT) return {};
    detail::posix::throw_posix_error("read directory entry", path);
}
void posix_rename_replace(
    const std::string& source, const std::string& target) {
    if (::rename(source.c_str(), target.c_str()) != 0) {
        const int code = errno;
        detail::throw_filesystem_error(
            std::error_code(code, std::generic_category()),
            "atomic rename failed", source + " -> " + target);
    }
}
bool posix_is_cross_device(const std::error_code& error) noexcept {
    return error == std::errc::cross_device_link;
}
void posix_sync_directory(const std::string& path) {
    unique_fd directory(
        ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!directory)
        detail::posix::throw_posix_error("open directory for sync", path);
    int result;
    do {
        result = ::fsync(directory.get());
    } while (result < 0 && errno == EINTR);
    if (result != 0) detail::posix::throw_posix_error("sync directory", path);
}
void posix_remove_entry(const std::string& path, RemovalKind kind) {
    const int result = kind == RemovalKind::Directory ? ::rmdir(path.c_str())
                                                      : ::unlink(path.c_str());
    if (result != 0)
        detail::posix::throw_posix_error("remove directory entry", path);
}
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
