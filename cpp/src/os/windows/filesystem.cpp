#include "mental1104/os/windows/operating_system.h"
#if M1104_OS_WINDOWS
#include <windows.h>

#include <vector>

#include "os/filesystem_internal.h"
#include "mental1104/c_api_raii.h"

namespace mental1104 {
namespace os {
WindowsOperatingSystem::WindowsOperatingSystem() = default;
WindowsOperatingSystem::~WindowsOperatingSystem() = default;
namespace {
/// 在构造异常文本前保存 GetLastError；operation/path
/// 仅用于诊断，不改变错误类别。
[[noreturn]] void throw_windows_error(
    const char* operation, const std::string& path) {
    const DWORD code = GetLastError();
    detail::throw_filesystem_error(
        std::error_code(static_cast<int>(code), std::system_category()),
        operation, path);
}

/// 校验并转换 UTF-8 path；返回独占宽字符副本，保留系统对相对路径的原有解释。
std::wstring wide_path(const std::string& path) {
    const int size = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (size == 0) throw_windows_error("invalid UTF-8 path", path);
    std::vector<wchar_t> buffer(static_cast<std::size_t>(size));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1,
            buffer.data(), size) == 0) {
        throw_windows_error("convert UTF-8 path", path);
    }
    return std::wstring(buffer.data());
}

/// 将 info 的原生属性归类；目录重解析点仍按链接移动，不遍历其目标。
EntryKind entry_kind(const BY_HANDLE_FILE_INFORMATION& info) noexcept {
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
        return EntryKind::SymbolicLink;
    return (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
               ? EntryKind::Directory
               : EntryKind::RegularFile;
}
}  // namespace

FileSnapshot WindowsOperatingSystem::do_inspect(const std::string& path) const {
    const std::wstring wide = wide_path(path);
    HANDLE handle = CreateFileW(wide.c_str(), 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
            return {};
        detail::throw_filesystem_error(
            std::error_code(static_cast<int>(code), std::system_category()),
            "open directory entry", path);
    }
    // 元信息读取不延长句柄生命周期；所有异常路径均关闭本次拥有的句柄。
    const auto guard = make_scope_exit([handle]() { CloseHandle(handle); });
    if (GetFileType(handle) != FILE_TYPE_DISK) {
        return FileSnapshot(EntryKind::Unsupported, {});
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info))
        throw_windows_error("read file identity", path);
    return FileSnapshot(entry_kind(info),
        FileIdentity{info.dwVolumeSerialNumber,
            (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) |
                info.nFileIndexLow});
}

bool WindowsOperatingSystem::do_is_cross_device(
    const std::error_code& error) const noexcept {
    return error ==
           std::error_code(ERROR_NOT_SAME_DEVICE, std::system_category());
}
void WindowsOperatingSystem::do_rename(const std::string& source,
    const std::string& target, bool overwrite) const {
    const std::wstring src = wide_path(source), dst = wide_path(target);
    // 不传 COPY_ALLOWED，目录后代检查及覆盖规则由内核原子裁决。
    if (!MoveFileExW(src.c_str(), dst.c_str(),
            overwrite ? MOVEFILE_REPLACE_EXISTING : 0)) {
        const DWORD code = GetLastError();
        detail::throw_filesystem_error(
            std::error_code(static_cast<int>(code), std::system_category()),
            "atomic rename failed", source + " -> " + target);
    }
}

void WindowsOperatingSystem::do_remove_entry(
    const std::string& path, RemovalKind kind) const {
    const std::wstring wide = wide_path(path);
    const DWORD attributes = GetFileAttributesW(wide.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        throw_windows_error("read directory entry for removal", path);
    const bool directory_link =
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
        (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const BOOL removed = kind == RemovalKind::Directory || directory_link
                             ? RemoveDirectoryW(wide.c_str())
                             : DeleteFileW(wide.c_str());
    if (!removed) throw_windows_error("remove directory entry", path);
}
}  // namespace os
}  // namespace mental1104
#endif
