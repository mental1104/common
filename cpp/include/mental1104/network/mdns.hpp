#pragma once

#include "mental1104/std/environment/compiler_support.h"

#include <cstdint>
#include <map>
#include <memory>
#if M1104_HAS_CXX17
#include <optional>
#endif
#include <string>

namespace mental1104 {
namespace network {

/// mDNS 服务发布和发现使用的服务描述。
struct MdnsServiceInfo {
    /// DNS-SD service type，例如 "_file-manager._tcp"。
    std::string service_type;

    /// 服务实例名称。
    std::string instance_name;

    /// 业务唯一标识，例如设备 SN。
    std::string identity_key;

    /// 服务监听端口。
    uint16_t port = 0;

    /// 额外 TXT 元数据。
    std::map<std::string, std::string> txt_records;
};

/// mDNS 服务访问端点。
struct MdnsEndpoint {
    /// 解析后的 IP 地址。
    std::string address;

    /// 服务端口。
    uint16_t port = 0;

    /// 服务 TXT 元数据。
    std::map<std::string, std::string> txt_records;
};

/// 查询结果为空表示没有可用端点。调用方与库需使用相同的标准配置。
#if M1104_HAS_CXX17
using MdnsLookupResult = std::optional<MdnsEndpoint>;
#else
using MdnsLookupResult = std::unique_ptr<MdnsEndpoint>;
#endif

/// 尚未接入 Avahi 或 Bonjour，不提供实际的服务发布和发现。
class MdnsClient {
public:
    MdnsClient();
    ~MdnsClient();

    MdnsClient(MdnsClient&&) noexcept;
    MdnsClient& operator=(MdnsClient&&) noexcept;

    MdnsClient(const MdnsClient&) = delete;
    MdnsClient& operator=(const MdnsClient&) = delete;

    /// 当前始终返回 false，即使服务信息完整也不会发布。
    bool Publish(const MdnsServiceInfo& service);

    /// 当前始终返回空结果，不发起网络查询。
    MdnsLookupResult FindByKey(
        const std::string& service_type,
        const std::string& identity_key);

    /// 当前无服务需要停止，可重复调用。
    void Stop();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace network
}  // namespace mental1104
