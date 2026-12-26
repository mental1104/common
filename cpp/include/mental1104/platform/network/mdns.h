#pragma once

#if (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L) || __cplusplus >= 201703L
#include <optional>
#endif

#include <cstdint>
#include <map>
#include <memory>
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
#if (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L) || __cplusplus >= 201703L
using MdnsLookupResult = std::optional<MdnsEndpoint>;
#else
using MdnsLookupResult = std::unique_ptr<MdnsEndpoint>;
#endif

/// 尚未接入 Avahi 或 Bonjour。Publish 始终失败，FindByKey 返回空，Stop 可重复调用。
class MdnsClient {
public:
    MdnsClient();
    ~MdnsClient();

    MdnsClient(MdnsClient&&) noexcept;
    MdnsClient& operator=(MdnsClient&&) noexcept;

    MdnsClient(const MdnsClient&) = delete;
    MdnsClient& operator=(const MdnsClient&) = delete;

    bool Publish(const MdnsServiceInfo& service);

    MdnsLookupResult FindByKey(
        const std::string& service_type,
        const std::string& identity_key);

    void Stop();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace network
}  // namespace mental1104
