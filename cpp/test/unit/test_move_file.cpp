#include <gtest/gtest.h>

#include <cerrno>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "mental1104/c_api_raii.h"
#include "mental1104/file/move.h"

#if !defined(_WIN32)
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
using mental1104::file::move_file;

/// 尽力删除 path 的测试资源，不跟随链接，不传播异常。
void erase_tree(const std::string& path) {
    struct stat info;
    if (::lstat(path.c_str(), &info)) return;
    if (S_ISDIR(info.st_mode)) {
        ::chmod(path.c_str(), 0700);
        DIR* directory = ::opendir(path.c_str());
        if (directory) {
            while (const dirent* entry = ::readdir(directory)) {
                const std::string name(entry->d_name);
                if (name != "." && name != "..") erase_tree(path + "/" + name);
            }
            ::closedir(directory);
        }
        ::rmdir(path.c_str());
    } else
        ::unlink(path.c_str());
}

/// 为单个场景独占临时目录，并在退出时自动回收。
struct TempDirectory {
    std::string path;
    /// 在 parent 中创建私有测试目录，失败抛系统异常。
    explicit TempDirectory(const std::string& parent = "/tmp") {
        const std::string pattern = parent + "/common-move-XXXXXX";
        std::vector<char> text(pattern.begin(), pattern.end());
        text.push_back('\0');
        if (!::mkdtemp(text.data()))
            throw std::system_error(errno, std::generic_category());
        this->path = text.data();
    }
    /// 只回收本对象创建的目录树。
    ~TempDirectory() { erase_tree(this->path); }
    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;
};

/// 写入 path 的 data 并关闭流；失败使当前场景失败。
void write_file(const std::string& path, const std::string& data) {
    std::ofstream output(path, std::ios::binary);
    output << data;
    output.close();
    ASSERT_TRUE(output.good());
}
/// 读取 path 的全部测试字节，返回拥有内容的字符串。
std::string read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>());
}
/// 判断 path 的目录项是否存在，不跟随悬空链接。
bool exists(const std::string& path) {
    struct stat info;
    return ::lstat(path.c_str(), &info) == 0;
}
/// 检查 root 与 /dev/shm 的真实设备是否不同，决定能否执行跨卷验收。
bool second_filesystem(const std::string& root) {
    struct stat a, b;
    return ::stat(root.c_str(), &a) == 0 && ::stat("/dev/shm", &b) == 0 &&
           a.st_dev != b.st_dev;
}
}  // namespace

/// 最小完整用法：准备源、公开调用、结果读取；TempDirectory 回收资源。
TEST(MoveFile, MinimalCompleteUsage) {
    TempDirectory root;
    const auto source = root.path + "/source", target = root.path + "/target";
    // 准备并关闭源文件，移动期间没有活动写入者。
    {
        std::ofstream output(source, std::ios::binary);
        output << "hello";
        ASSERT_TRUE(output.good());
    }
    move_file(source, target);
    // 断言实际内容和源路径，离开作用域自动清理测试文件。
    EXPECT_EQ(read_file(target), "hello");
    EXPECT_FALSE(exists(source));
}

/// 用 volume 决定同卷或真实跨卷，覆盖空/大文件、权限/mtime、目录和链接。
class MoveFileVolumes : public testing::TestWithParam<bool> {};

/// 文件数据、必要元信息和符号链接文本在同卷/跨卷保持；目录不跟随链接。
TEST_P(MoveFileVolumes, FilesTreesAndMetadata) {
    TempDirectory root;
    if (GetParam() && !second_filesystem(root.path))
        GTEST_SKIP() << "second filesystem unavailable";
    TempDirectory dest(GetParam() ? "/dev/shm" : root.path);
    for (const std::size_t size :
        {std::size_t(0), std::size_t(17), std::size_t(2 * 1024 * 1024 + 137)}) {
        const auto source = root.path + "/source",
                   target = dest.path + "/target";
        std::string data(size, '\0');
        for (std::size_t i = 0; i < size; ++i)
            data[i] = static_cast<char>(i % 251);
        write_file(source, data);
        ASSERT_EQ(::chmod(source.c_str(), 0640), 0);
        const timespec times[] = {
            {1600000000, 123456789}, {1600000000, 123456789}};
        ASSERT_EQ(::utimensat(AT_FDCWD, source.c_str(), times, 0), 0);
        ASSERT_NO_THROW(move_file(source, target));
        EXPECT_EQ(read_file(target), data);
        EXPECT_FALSE(exists(source));
        struct stat info;
        ASSERT_EQ(::stat(target.c_str(), &info), 0);
        EXPECT_EQ(static_cast<mode_t>(info.st_mode & 0777),
            static_cast<mode_t>(0640));
#if defined(__APPLE__)
        EXPECT_EQ(info.st_mtimespec.tv_nsec, 123456789);
#else
        EXPECT_EQ(info.st_mtim.tv_nsec, 123456789);
#endif
        ASSERT_EQ(::unlink(target.c_str()), 0);
    }
    const auto source = root.path + "/tree",
               target = dest.path + "/tree-target";
    ASSERT_EQ(::mkdir(source.c_str(), 0700), 0);
    ASSERT_EQ(::mkdir((source + "/empty").c_str(), 0700), 0);
    write_file(source + "/data", "tree");
    ASSERT_EQ(
        ::link((source + "/data").c_str(), (source + "/alias").c_str()), 0);
    ASSERT_EQ(::symlink("missing", (source + "/link").c_str()), 0);
    ASSERT_NO_THROW(move_file(source, target));
    EXPECT_EQ(read_file(target + "/data"), "tree");
    EXPECT_EQ(read_file(target + "/alias"), "tree");
    EXPECT_TRUE(exists(target + "/empty"));
    char link[64];
    const auto n = ::readlink((target + "/link").c_str(), link, sizeof(link));
    ASSERT_GT(n, 0);
    EXPECT_EQ(std::string(link, static_cast<std::size_t>(n)), "missing");
    ASSERT_EQ(::symlink("missing-root", (root.path + "/root-link").c_str()), 0);
    ASSERT_NO_THROW(
        move_file(root.path + "/root-link", dest.path + "/moved-link"));
}

/// 默认不覆盖，显式覆盖按原生类型规则工作；非空目录不合并，空目录可替换。
TEST_P(MoveFileVolumes, ConflictAndOverwrite) {
    TempDirectory root;
    if (GetParam() && !second_filesystem(root.path))
        GTEST_SKIP() << "second filesystem unavailable";
    TempDirectory dest(GetParam() ? "/dev/shm" : root.path);
    const auto source = root.path + "/source", target = dest.path + "/target";
    write_file(source, "new");
    ASSERT_EQ(::symlink("missing", target.c_str()), 0);
    EXPECT_THROW(move_file(source, target), std::system_error);
    EXPECT_EQ(read_file(source), "new");
    ASSERT_NO_THROW(move_file(source, target, true));
    EXPECT_EQ(read_file(target), "new");
    ASSERT_EQ(::unlink(target.c_str()), 0);
    ASSERT_EQ(::mkdir(source.c_str(), 0700), 0);
    ASSERT_EQ(::mkdir(target.c_str(), 0700), 0);
    write_file(target + "/old", "old");
    write_file(source + "/new", "new");
    ASSERT_EQ(::chmod(source.c_str(), 0500), 0);
    EXPECT_THROW(move_file(source, target, true), std::system_error);
    ASSERT_EQ(::chmod(source.c_str(), 0700), 0);
    EXPECT_EQ(read_file(target + "/old"), "old");
    ASSERT_EQ(::unlink((target + "/old").c_str()), 0);
    ASSERT_NO_THROW(move_file(source, target, true));
}
INSTANTIATE_TEST_SUITE_P(
    SameAndRealCrossVolume, MoveFileVolumes, testing::Bool());

/// 同路径/硬链接/后代、FIFO 及缺失目标父目录均不会导致源丢失。
TEST(MoveFile, RejectsAliasesSpecialAndMissing) {
    TempDirectory root;
    const auto source = root.path + "/source", alias = root.path + "/alias";
    write_file(source, "safe");
    ASSERT_EQ(::link(source.c_str(), alias.c_str()), 0);
    EXPECT_THROW(move_file(source, source, true), std::system_error);
    EXPECT_THROW(move_file(source, alias, true), std::system_error);
    EXPECT_THROW(
        move_file(source, root.path + "/missing/target"), std::system_error);
    EXPECT_EQ(read_file(source), "safe");
    const auto tree = root.path + "/tree";
    ASSERT_EQ(::mkdir(tree.c_str(), 0700), 0);
    EXPECT_THROW(move_file(tree, tree + "/child"), std::system_error);
    const auto fifo = root.path + "/fifo";
    ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);
    EXPECT_THROW(move_file(fifo, root.path + "/target"), std::system_error);
}

namespace {
/// 断言 directory 没有遗留本次临时容器，目录流在所有断言路径自动关闭。
void expect_no_staging_entries(const std::string& directory) {
    DIR* stream = ::opendir(directory.c_str());
    ASSERT_NE(stream, nullptr);
    const auto guard =
        mental1104::make_scope_exit([stream]() { ::closedir(stream); });
    while (const dirent* entry = ::readdir(stream)) {
        EXPECT_NE(std::string(entry->d_name).compare(0, 6, ".move-"), 0);
    }
}
}  // namespace

/// 非法路径和缺失源通过公开入口拒绝，原有源与目标内容保持不变。
TEST(MoveFile, InvalidPathsPreserveEntries) {
    TempDirectory root;
    const auto source = root.path + "/source", target = root.path + "/target";
    write_file(source, "source");
    write_file(target, "target");
    for (const std::string& invalid : {std::string(),
             target + std::string("\0suffix", 7), root.path + "/."}) {
        EXPECT_THROW(move_file(source, invalid, true), std::system_error);
    }
    EXPECT_THROW(
        move_file(root.path + "/missing", target, true), std::system_error);
    EXPECT_EQ(read_file(source), "source");
    EXPECT_EQ(read_file(target), "target");
}

/// 真实跨卷复制遇到不支持的子项时，源树和旧目标完整保留，私有临时副本回收。
TEST(MoveFile, CrossFilesystemCopyFailurePreservesEntries) {
    TempDirectory root;
    if (!second_filesystem(root.path))
        GTEST_SKIP() << "second filesystem unavailable";
    TempDirectory dest("/dev/shm");
    const auto source = root.path + "/source", target = dest.path + "/target";
    ASSERT_EQ(::mkdir(source.c_str(), 0700), 0);
    write_file(source + "/a", "copied before failure");
    ASSERT_EQ(::mkfifo((source + "/z-fifo").c_str(), 0600), 0);
    write_file(target, "old target");
    try {
        move_file(source, target, true);
        FAIL() << "unsupported source entry accepted";
    } catch (const std::system_error& error) {
        EXPECT_EQ(error.code(),
            std::make_error_code(std::errc::operation_not_supported));
    }
    EXPECT_EQ(read_file(source + "/a"), "copied before failure");
    EXPECT_TRUE(exists(source + "/z-fifo"));
    EXPECT_EQ(read_file(target), "old target");
    expect_no_staging_entries(dest.path);
}
#else
#include <windows.h>
namespace {
/// 将 path 转成公开接口约定的 UTF-8 路径；失败抛保留系统原因的异常。
std::string utf8_path(const std::wstring& path) {
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        path.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size == 0)
        throw std::system_error(
            GetLastError(), std::system_category(), "encode test path");
    std::vector<char> buffer(static_cast<std::size_t>(size));
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), -1,
            buffer.data(), size, nullptr, nullptr) == 0) {
        throw std::system_error(
            GetLastError(), std::system_category(), "encode test path");
    }
    return std::string(buffer.data());
}

/// 将测试 data 写入宽字符 path，句柄只由本函数拥有，所有异常路径均关闭。
void write_windows_file(const std::wstring& path, const std::string& data) {
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        throw std::system_error(
            GetLastError(), std::system_category(), "create test file");
    const auto guard =
        mental1104::make_scope_exit([handle]() { CloseHandle(handle); });
    DWORD written = 0;
    if (!WriteFile(handle, data.data(), static_cast<DWORD>(data.size()),
            &written, nullptr)) {
        throw std::system_error(
            GetLastError(), std::system_category(), "write test file");
    }
    ASSERT_EQ(written, data.size());
}

/// 读取宽字符 path 的全部测试内容，返回拥有的字符串；句柄退出时关闭。
std::string read_windows_file(const std::wstring& path) {
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        throw std::system_error(
            GetLastError(), std::system_category(), "open test file");
    const auto guard =
        mental1104::make_scope_exit([handle]() { CloseHandle(handle); });
    std::string data;
    char buffer[64];
    for (;;) {
        DWORD count = 0;
        if (!ReadFile(handle, buffer, static_cast<DWORD>(sizeof(buffer)),
                &count, nullptr)) {
            throw std::system_error(
                GetLastError(), std::system_category(), "read test file");
        }
        if (count == 0) return data;
        data.append(buffer, count);
    }
}

/// 拥有 Windows 同卷测试文件；原生验证使用宽路径，公开调用统一使用 UTF-8。
class WindowsMoveFile : public testing::Test {
protected:
    std::string source, target;
    std::wstring source_wide, target_wide;
    /// 系统分配临时文件名，不依赖当前 ANSI 代码页或固定 ASCII 用户目录。
    void SetUp() override {
        wchar_t folder[MAX_PATH], file[MAX_PATH];
        const DWORD length = GetTempPathW(MAX_PATH, folder);
        ASSERT_GT(length, 0u);
        ASSERT_LT(length, static_cast<DWORD>(MAX_PATH));
        ASSERT_NE(GetTempFileNameW(folder, L"m11", 0, file), 0u);
        this->source_wide = file;
        this->target_wide = this->source_wide + L"-target";
        this->source = utf8_path(this->source_wide);
        this->target = utf8_path(this->target_wide);
    }
    /// 回收本场景拥有的文件或空目录，断言失败同样执行，不递归删除外部内容。
    void TearDown() override {
        DeleteFileW(this->source_wide.c_str());
        DeleteFileW(this->target_wide.c_str());
        RemoveDirectoryW(this->source_wide.c_str());
        RemoveDirectoryW(this->target_wide.c_str());
    }
};
}  // namespace

/// Windows 最小完整用法：写入并关闭源、公开移动、读目标和确认源消失；fixture
/// 回收目标。
TEST_F(WindowsMoveFile, MinimalCompleteUsage) {
    write_windows_file(this->source_wide, "hello");
    mental1104::file::move_file(this->source, this->target);
    EXPECT_EQ(
        GetFileAttributesW(this->source_wide.c_str()), INVALID_FILE_ATTRIBUTES);
    EXPECT_EQ(read_windows_file(this->target_wide), "hello");
}

/// 默认拒绝覆盖及同路径别名，显式覆盖才替换目标，源路径随后消失。
TEST_F(WindowsMoveFile, ConflictsAndOverwrite) {
    write_windows_file(this->source_wide, "new");
    write_windows_file(this->target_wide, "old");
    EXPECT_THROW(mental1104::file::move_file(this->source, this->target),
        std::system_error);
    EXPECT_THROW(mental1104::file::move_file(this->source, this->source, true),
        std::system_error);
    EXPECT_EQ(read_windows_file(this->source_wide), "new");
    EXPECT_EQ(read_windows_file(this->target_wide), "old");
    mental1104::file::move_file(this->source, this->target, true);
    EXPECT_EQ(read_windows_file(this->target_wide), "new");
    EXPECT_EQ(
        GetFileAttributesW(this->source_wide.c_str()), INVALID_FILE_ATTRIBUTES);
}

/// 非 ASCII 目标始终走公开 UTF-8 接口，并由独立宽字符调用核验真实产物。
TEST_F(WindowsMoveFile, UnicodeTarget) {
    this->target_wide += L"-\u79fb\u52a8\u7ed3\u679c";
    this->target = utf8_path(this->target_wide);
    write_windows_file(this->source_wide, "unicode target");
    mental1104::file::move_file(this->source, this->target);
    EXPECT_EQ(read_windows_file(this->target_wide), "unicode target");
    EXPECT_EQ(
        GetFileAttributesW(this->source_wide.c_str()), INVALID_FILE_ATTRIBUTES);
}

/// 真实文件句柄禁止删除共享时，公开移动保留 Win32 错误及源文件。
TEST_F(WindowsMoveFile, LockedSourcePreservesEntries) {
    const HANDLE locked = CreateFileW(this->source_wide.c_str(), GENERIC_READ,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(locked, INVALID_HANDLE_VALUE);
    const auto guard =
        mental1104::make_scope_exit([locked]() { CloseHandle(locked); });
    try {
        mental1104::file::move_file(this->source, this->target);
        FAIL() << "locked source moved";
    } catch (const std::system_error& error) {
        EXPECT_EQ(error.code(),
            std::error_code(ERROR_SHARING_VIOLATION, std::system_category()));
    }
    EXPECT_NE(
        GetFileAttributesW(this->source_wide.c_str()), INVALID_FILE_ATTRIBUTES);
    EXPECT_EQ(
        GetFileAttributesW(this->target_wide.c_str()), INVALID_FILE_ATTRIBUTES);
}

/// 移入自身后代由 Windows 原子命名拒绝，失败不会移除源目录。
TEST_F(WindowsMoveFile, RejectsDirectoryDescendant) {
    ASSERT_TRUE(DeleteFileW(this->source_wide.c_str()));
    ASSERT_TRUE(CreateDirectoryW(this->source_wide.c_str(), nullptr));
    EXPECT_THROW(
        mental1104::file::move_file(this->source, this->source + "\\child"),
        std::system_error);
    const DWORD attributes = GetFileAttributesW(this->source_wide.c_str());
    ASSERT_NE(attributes, INVALID_FILE_ATTRIBUTES);
    EXPECT_NE(attributes & FILE_ATTRIBUTE_DIRECTORY, 0u);
}
#endif
