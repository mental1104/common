#include "os/move.h"
#if !M1104_OS_WINDOWS
#include "os/posix/filesystem_internal.h"

namespace mental1104 {
namespace os {
namespace detail {
namespace {
/// 复核 path 的 before 快照；mode 决定比较范围，给 OS
/// 诊断补上移动协议的上下文。
void verify_source(const std::string& path, const struct stat& before,
    posix::Verification mode = posix::Verification::Complete) {
    try {
        posix::verify_entry(path, before, mode);
    } catch (const std::system_error& error) {
        throw_move_error(error.code(), "source changed during move", path);
    }
}
/// 复制过的源树及其复核清单；只拥有快照，临时副本由
/// posix::TemporaryDirectory 拥有。
class SourceTree {
public:
    /// 保存 source 路径副本；只维护本次复制与清理需要的快照。
    explicit SourceTree(const std::string& source) : source_(source) {}
    SourceTree(const SourceTree&) = delete;
    SourceTree& operator=(const SourceTree&) = delete;
    /// 将源复制到私有 target，并更新本对象的快照清单；发布前不删除源。
    void copy_to(const std::string& target) {
        this->copy_entry(this->source_, target);
    }
    /// 复核本次复制的所有源项；检测只能发现可观察变化，不能代替调用方排他访问。
    void verify_unchanged() const {
        for (const auto& entry : this->entries_)
            verify_source(entry.path, entry.info);
    }
    /// 发布后按清单后序删除源；失败保留目标和剩余源，不递归删除未知新增项。
    void remove_source() {
        try {
            this->verify_unchanged();
        } catch (const std::system_error& error) {
            throw_move_error(error.code(),
                "target published; verify source before cleanup",
                this->source_);
        }
        for (auto it = this->entries_.rbegin(); it != this->entries_.rend();
             ++it) {
            try {
                // 删除硬链接兄弟会改变同 inode 的
                // ctime；全树复核后这里只检查实体及模式。
                verify_source(
                    it->path, it->info, posix::Verification::IdentityOnly);
                current().remove_entry(it->path,
                    S_ISDIR(it->info.st_mode) ? os::RemovalKind::Directory
                                              : os::RemovalKind::NonDirectory);
            } catch (const std::system_error& error) {
                throw_move_error(error.code(),
                    "target published; source cleanup failed", it->path);
            }
            try {
                current().sync_directory(posix::parent_path(it->path));
            } catch (const std::system_error& error) {
                throw_move_error(error.code(),
                    "target published; sync after source removal failed",
                    it->path);
            }
        }
    }

private:
    /// 单个源路径及其本机快照；不持有打开的文件或复制目标。
    struct Entry {
        std::string path;
        struct stat info;
    };

    /// 复制 source 到 target 并登记快照，分派只依据源的本机类型，不跟随链接。
    void copy_entry(const std::string& source, const std::string& target) {
        const struct stat info = posix::read_metadata(source);
        this->entries_.push_back(Entry{source, info});
        switch (posix::entry_kind(info)) {
            case os::EntryKind::RegularFile:
                this->copy_regular(source, target, info);
                break;
            case os::EntryKind::SymbolicLink:
                this->copy_link(source, target, info);
                break;
            case os::EntryKind::Directory:
                this->copy_directory(source, target, info);
                break;
            default:
                throw_move_error(
                    std::make_error_code(std::errc::operation_not_supported),
                    "unsupported source type", source);
        }
        verify_source(source, info);
    }

    /// 独占创建 target，复制 source 并读回校验；before
    /// 是原始快照，文件描述符在本方法内关闭。
    void copy_regular(const std::string& source, const std::string& target,
        const struct stat& before) {
        unique_fd input = posix::open_copy_source(source, before);
        unique_fd output = posix::create_private_file(target);
        try {
            posix::copy_and_verify(input.get(), output.get(),
                static_cast<std::uint64_t>(before.st_size));
        } catch (const std::system_error& error) {
            throw_move_error(
                error.code(), "copy and verify file", source + " -> " + target);
        }
        posix::finish_copy(target, output.get(), before);
        posix::close_file(std::move(output), target);
    }

    /// 只复制 source 的链接文本到 target；info 用于恢复链接本身的时间。
    void copy_link(const std::string& source, const std::string& target,
        const struct stat& info) {
        posix::create_link(target, posix::read_link(source), info);
    }

    /// 在 target 建立私有目录并复制 source 子项；info
    /// 的权限与时间在递归结束后恢复并同步。
    void copy_directory(const std::string& source, const std::string& target,
        const struct stat& info) {
        unique_fd directory = posix::create_private_directory(target);
        for (const auto& name : posix::children(source))
            this->copy_entry(source + "/" + name, target + "/" + name);
        posix::finish_copy(target, directory.get(), info);
    }

    std::string source_;
    std::vector<Entry> entries_;
};
}  // namespace

std::string normalize_move_path(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos) {
        throw_move_error(std::make_error_code(std::errc::invalid_argument),
            "invalid move path", path);
    }
    std::string result(path);
    while (result.size() > 1 && result.back() == '/') result.pop_back();
    const std::string name = result.substr(result.find_last_of('/') + 1);
    if (result == "/" || name == "." || name == "..")
        throw_move_error(std::make_error_code(std::errc::invalid_argument),
            "invalid move path", path);
    return result;
}

void reject_descendant(
    const os::FileSnapshot& source, const std::string& target) {
    if (source.kind() != os::EntryKind::Directory) return;
    std::string cursor = posix::real_path(posix::parent_path(target));
    for (;;) {
        if (source.same_file_as(os::current().inspect(cursor))) {
            throw_move_error(std::make_error_code(std::errc::invalid_argument),
                "target is inside source", target);
        }
        if (cursor == "/") return;
        cursor = posix::parent_path(cursor);
    }
}

void move_across_filesystems(
    const std::string& source, const std::string& target, bool overwrite) {
    posix::TemporaryDirectory stage(posix::parent_path(target), ".move-");
    SourceTree tree(source);
    const std::string payload = stage.path() + "/payload";
    tree.copy_to(payload);
    tree.verify_unchanged();
    current().sync_directory(stage.path());
    current().sync_directory(posix::parent_path(target));
    current().rename(payload, target, overwrite);
    // 发布是不可回滚的边界；后续异常保留完整目标及尚未删除的源。
    try {
        stage.remove_empty();
        current().sync_directory(posix::parent_path(target));
    } catch (const std::system_error& error) {
        throw_move_error(
            error.code(), "target published; directory sync failed", target);
    }
    tree.remove_source();
}
}  // namespace detail
}  // namespace os
}  // namespace mental1104
#endif
