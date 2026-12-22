#include "mental1104/platform/file/move.h"

#include "platform/os/move.h"
namespace mental1104 {
namespace file {
namespace backend = os::detail;
using backend::throw_move_error;
namespace {
void verify_rename(const std::string& source, const std::string& target) {
    std::error_code source_error;
    try {
        if (os::current().inspect(source).exists()) {
            source_error =
                std::make_error_code(std::errc::device_or_resource_busy);
        }
    } catch (const std::system_error& error) {
        source_error = error.code();
    }
    if (os::current().supports_directory_sync()) {
        try {
            backend::sync_move_parent(target);
            backend::sync_move_parent(source);
        } catch (const std::system_error& error) {
            throw_move_error(error.code(),
                "rename completed; directory sync failed",
                source + " -> " + target);
        }
    }
    if (source_error) {
        throw_move_error(source_error,
            "rename completed; source remains or cannot be checked",
            source + " -> " + target);
    }
}
}  // namespace

void move_file(
    const std::string& source, const std::string& target, bool overwrite) {
    const std::string src = backend::normalize_move_path(source);
    const std::string dst = backend::normalize_move_path(target);
    const os::FileSnapshot original = os::current().inspect(src);
    if (!original.exists()) {
        throw_move_error(
            std::make_error_code(std::errc::no_such_file_or_directory),
            "move source not found", src);
    }
    if (original.kind() == os::EntryKind::Unsupported) {
        throw_move_error(
            std::make_error_code(std::errc::operation_not_supported),
            "unsupported source type", src);
    }
    if (original.same_file_as(os::current().inspect(dst))) {
        throw_move_error(std::make_error_code(std::errc::invalid_argument),
            "source and target are aliases", src + " -> " + dst);
    }
    backend::reject_descendant(original, dst);
    try {
        os::current().rename(src, dst, overwrite);
    } catch (const std::system_error& error) {
        // 只捕获命名阶段；发布后的验证失败不得重新进入复制或命名。
        if (!os::current().is_cross_device(error.code())) {
            throw_move_error(
                error.code(), "atomic rename failed", src + " -> " + dst);
        }
        backend::move_across_filesystems(src, dst, overwrite);
        return;
    }
    verify_rename(src, dst);
}
}  // namespace file
}  // namespace mental1104
