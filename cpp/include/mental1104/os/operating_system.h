#ifndef MENTAL1104_OS_OPERATING_SYSTEM_H
#define MENTAL1104_OS_OPERATING_SYSTEM_H
#include <string>
#include <system_error>

#include "mental1104/std/environment/platform_support.h"
#include "mental1104/os/filesystem.h"

namespace mental1104 {
namespace os {
namespace detail {
/// 校验 path 不为空且不含 NUL；失败抛 invalid_argument 系统异常。
void validate_path(const std::string& path);
/// 明确报告 path 的目录同步不支持，始终抛 operation_not_supported 系统异常。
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
    /// 不跟随 path 最终目录项的链接，返回类型及身份；缺失返回空快照，查询错误抛
    /// system_error。 path 在 POSIX 按原始字节解释，在 Windows 为
    /// UTF-8；非根目录项不带末尾分隔符。
    FileSnapshot inspect(const std::string& path) const {
        detail::validate_path(path);
        return this->derived().do_inspect(path);
    }
    /// 原子移动 source 到最终 target；overwrite
    /// 默认禁止覆盖，不合并目录或复制跨卷数据。
    /// 两端路径须稳定，目标父目录已存在；不支持排他命名时明确报错。
    /// 失败保留原生错误码与路径；成功不承诺目录项已持久化。
    void rename(const std::string& source, const std::string& target,
        bool overwrite = false) const {
        detail::validate_path(source);
        detail::validate_path(target);
        this->derived().do_rename(source, target, overwrite);
    }
    /// 判断 error 是否是本机明确的跨文件系统错误；不按诊断文本推测。
    bool is_cross_device(const std::error_code& error) const noexcept {
        return this->derived().do_is_cross_device(error);
    }
    /// 返回平台是否提供目录同步入口，不保证每个挂载点都支持同步。
    bool supports_directory_sync() const noexcept {
        return this->derived().do_supports_directory_sync();
    }
    /// 同步已存在的 path 目录，错误或平台不支持时抛
    /// system_error；不刷新目录内所有文件的数据。
    void sync_directory(const std::string& path) const {
        detail::validate_path(path);
        if (!this->supports_directory_sync())
            detail::unsupported_directory_sync(path);
        this->derived().do_sync_directory(path);
    }
    /// 删除 path 单项，kind
    /// 区分目录和非目录，不递归删除链接目标；目录必须为空。 Windows
    /// 目录链接使用 NonDirectory，内部选择系统所需入口；缺失及其他错误抛
    /// system_error。
    void remove_entry(const std::string& path, RemovalKind kind) const {
        detail::validate_path(path);
        this->derived().do_remove_entry(path, kind);
    }

protected:
    /// CRTP 基类无资源；只允许具体实现管理完整对象的生命周期。
    OperatingSystem() = default;
    /// 禁止经静态基类删除派生对象，无需虚析构或虚表。
    ~OperatingSystem() = default;
    /// 默认不提供目录同步；支持的派生类须同时实现同步钩子。
    bool do_supports_directory_sync() const noexcept { return false; }
    /// 默认明确报告 path 不支持同步，不将空操作作为成功。
    void do_sync_directory(const std::string& path) const {
        detail::unsupported_directory_sync(path);
    }

private:
    /// 返回当前完整对象的只读静态实现，借用不超过本对象生命周期。
    const Derived& derived() const noexcept {
        return static_cast<const Derived&>(*this);
    }
};

}  // namespace os
}  // namespace mental1104
#endif
