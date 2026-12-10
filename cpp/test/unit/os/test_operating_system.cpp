#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <type_traits>

#include "mental1104/os/native.h"
#if M1104_OS_WINDOWS
#include <windows.h>
#else
#include <cerrno>
#include <cstdlib>
#endif

namespace {
// 本机实现必须保持静态分派；基类不能独立销毁，避免通过基类删除完整对象。
static_assert(
    !std::is_polymorphic<mental1104::os::NativeOperatingSystem>::value,
    "OS implementations must use static dispatch");
static_assert(!std::is_destructible<mental1104::os::OperatingSystem<
                  mental1104::os::NativeOperatingSystem>>::value,
    "CRTP base must not expose independent destruction");

/// 独占当前测试工作目录中的 ASCII 子目录；资源准备不依赖待测 OS 入口。
class TestDirectory {
public:
    /// 原生原子创建私有目录，避免预检查竞争；路径保持相对形式以支持 Unicode
    /// 工作目录。
    TestDirectory() {
#if M1104_OS_WINDOWS
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            this->path_ = ".m1104-os-" + std::to_string(GetCurrentProcessId()) +
                          "-" + std::to_string(GetTickCount64()) + "-" +
                          std::to_string(attempt);
            if (CreateDirectoryA(this->path_.c_str(), nullptr)) return;
            const DWORD error = GetLastError();
            if (error != ERROR_ALREADY_EXISTS)
                throw std::system_error(static_cast<int>(error),
                    std::system_category(), "create OS test directory");
        }
        throw std::system_error(std::make_error_code(std::errc::file_exists),
            "cannot reserve OS test directory");
#else
        this->path_ = ".m1104-os-XXXXXX";
        if (!::mkdtemp(&this->path_[0]))
            throw std::system_error(
                errno, std::generic_category(), "create OS test directory");
#endif
    }
    /// 只回收场景已知文件及空根目录，失败不覆盖测试诊断，不递归删除外部路径。
    ~TestDirectory() noexcept {
        try {
            for (const char* name : {"source", "target", "existing"})
                std::remove((this->path_ + "/" + name).c_str());
            mental1104::os::current().remove_entry(
                this->path_, mental1104::os::RemovalKind::Directory);
        } catch (...) {
        }
    }
    TestDirectory(const TestDirectory&) = delete;
    TestDirectory& operator=(const TestDirectory&) = delete;
    /// 返回场景根路径的借用，生命周期不超过本对象。
    const std::string& path() const noexcept { return this->path_; }

private:
    std::string path_;
};

/// 读取 path 的全部测试文本，返回拥有的副本；流退出时自动关闭。
std::string read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>());
}
}  // namespace

/// 最小完整用法：准备并关闭源，经 OS
/// 基类查询、命名、读取、按能力同步并删除，最后回收目录。
TEST(OperatingSystem, MinimalCompleteUsage) {
    TestDirectory directory;
    const std::string source = directory.path() + "/source",
                      target = directory.path() + "/target";
    {
        std::ofstream output(source, std::ios::binary);
        output << "hello";
        ASSERT_TRUE(output.good());
    }
    const auto& system = mental1104::os::current();
    const auto before = system.inspect(source);
    ASSERT_EQ(before.kind(), mental1104::os::EntryKind::RegularFile);
    system.rename(source, target);
    EXPECT_FALSE(system.inspect(source).exists());
    EXPECT_TRUE(before.same_file_as(system.inspect(target)));
    EXPECT_EQ(read_file(target), "hello");
    if (system.supports_directory_sync())
        system.sync_directory(directory.path());
    system.remove_entry(target, mental1104::os::RemovalKind::NonDirectory);
    EXPECT_FALSE(system.inspect(target).exists());
}

/// 默认冲突必须保留两端，显式替换才发布新内容；基类调用不依赖具体操作系统类型。
TEST(OperatingSystem, ConflictAndExplicitReplace) {
    TestDirectory directory;
    const auto source = directory.path() + "/source",
               target = directory.path() + "/target";
    {
        std::ofstream output(source);
        output << "new";
    }
    {
        std::ofstream output(target);
        output << "old";
    }
    const auto& system = mental1104::os::current();
    EXPECT_THROW(system.rename(source, target), std::system_error);
    EXPECT_EQ(read_file(source), "new");
    EXPECT_EQ(read_file(target), "old");
    system.rename(source, target, true);
    EXPECT_EQ(read_file(target), "new");
    EXPECT_FALSE(system.inspect(source).exists());
}

/// 非法路径在基类入口统一拒绝，不把含 NUL 的字符串截短后交给本机 API。
TEST(OperatingSystem, CommonPathValidationPreservesSource) {
    TestDirectory directory;
    const auto source = directory.path() + "/source";
    {
        std::ofstream output(source);
        output << "safe";
    }
    const auto& system = mental1104::os::current();
    for (const std::string& path : {std::string(),
             directory.path() + "/target" + std::string("\0suffix", 7)}) {
        try {
            system.rename(source, path);
            FAIL() << "invalid path accepted";
        } catch (const std::system_error& error) {
            EXPECT_EQ(error.code(),
                std::make_error_code(std::errc::invalid_argument));
        }
        EXPECT_THROW(system.inspect(path), std::system_error);
        EXPECT_THROW(system.sync_directory(path), std::system_error);
        EXPECT_THROW(system.remove_entry(
                         path, mental1104::os::RemovalKind::NonDirectory),
            std::system_error);
    }
    EXPECT_EQ(read_file(source), "safe");
}

/// 单项删除不能递归清空非空目录，也不能用目录入口删除普通文件。
TEST(OperatingSystem, RemovalDoesNotTraverseDirectories) {
    TestDirectory directory;
    const auto source = directory.path() + "/source";
    {
        std::ofstream output(source);
        output << "retained";
    }
    const auto& system = mental1104::os::current();
    EXPECT_THROW(system.remove_entry(
                     directory.path(), mental1104::os::RemovalKind::Directory),
        std::system_error);
    EXPECT_THROW(
        system.remove_entry(source, mental1104::os::RemovalKind::Directory),
        std::system_error);
    EXPECT_EQ(read_file(source), "retained");
    const auto missing = system.inspect(directory.path() + "/target");
    EXPECT_FALSE(missing.exists());
    EXPECT_FALSE(missing.same_file_as(missing));
}

/// 目录同步能力是平台契约；不支持时明确失败，不能把空操作当作已同步。
TEST(OperatingSystem, DirectorySyncCapability) {
    TestDirectory directory;
    const auto& system = mental1104::os::current();
#if M1104_OS_WINDOWS
    EXPECT_FALSE(system.supports_directory_sync());
    try {
        system.sync_directory(directory.path());
        FAIL() << "unsupported sync accepted";
    } catch (const std::system_error& error) {
        EXPECT_EQ(error.code(),
            std::make_error_code(std::errc::operation_not_supported));
    }
    EXPECT_TRUE(system.is_cross_device(
        std::error_code(ERROR_NOT_SAME_DEVICE, std::system_category())));
    EXPECT_FALSE(system.is_cross_device(
        std::error_code(ERROR_ACCESS_DENIED, std::system_category())));
#else
    EXPECT_TRUE(system.supports_directory_sync());
    EXPECT_NO_THROW(system.sync_directory(directory.path()));
    EXPECT_TRUE(system.is_cross_device(
        std::make_error_code(std::errc::cross_device_link)));
    EXPECT_FALSE(system.is_cross_device(
        std::make_error_code(std::errc::permission_denied)));
#endif
}
