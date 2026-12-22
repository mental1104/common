#ifndef MENTAL1104_OS_OPERATING_SYSTEM_H
#define MENTAL1104_OS_OPERATING_SYSTEM_H
#include <string>
#include <system_error>

#include "mental1104/foundation/std/environment/platform_support.h"
#include "mental1104/platform/os/filesystem.h"

namespace mental1104 {
namespace os {
namespace detail {
void validate_path(const std::string& path);
[[noreturn]] void unsupported_directory_sync(const std::string& path);
}  // namespace detail
/// 本机系统能力的统一入口；公共方法固定校验和错误契约，派生类只实现系统差异。
/// Derived 固定为本机具体系统类型，以 CRTP 静态分派，不支持运行时换后端。
/// 对象不持有文件资源或可变配置，可并发调用；调用方仍须保证操作路径没有并发修改。
template <class Derived>
class OperatingSystem {
public:
    OperatingSystem(const OperatingSystem&) = delete;
    OperatingSystem& operator=(const OperatingSystem&) = delete;
    FileSnapshot inspect(const std::string& path) const {
        detail::validate_path(path);
        return this->derived().do_inspect(path);
    }
    void rename(const std::string& source, const std::string& target,
        bool overwrite = false) const {
        detail::validate_path(source);
        detail::validate_path(target);
        this->derived().do_rename(source, target, overwrite);
    }
    bool is_cross_device(const std::error_code& error) const noexcept {
        return this->derived().do_is_cross_device(error);
    }
    bool supports_directory_sync() const noexcept {
        return this->derived().do_supports_directory_sync();
    }
    void sync_directory(const std::string& path) const {
        detail::validate_path(path);
        if (!this->supports_directory_sync())
            detail::unsupported_directory_sync(path);
        this->derived().do_sync_directory(path);
    }
    void remove_entry(const std::string& path, RemovalKind kind) const {
        detail::validate_path(path);
        this->derived().do_remove_entry(path, kind);
    }

protected:
    OperatingSystem() = default;
    ~OperatingSystem() = default;
    bool do_supports_directory_sync() const noexcept { return false; }
    void do_sync_directory(const std::string& path) const {
        detail::unsupported_directory_sync(path);
    }

private:
    const Derived& derived() const noexcept {
        return static_cast<const Derived&>(*this);
    }
};

}  // namespace os
}  // namespace mental1104
#endif
