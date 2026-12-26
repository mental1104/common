#include "mental1104/platform/network/mdns.h"

namespace mental1104 {
namespace network {

class MdnsClient::Impl {
public:
    /// 当前实现预留给平台 backend。
    ///
    /// 后续根据编译平台注入 Avahi 或 Bonjour 实现，公共 API 不感知具体库。
};

MdnsClient::MdnsClient() : impl_(new Impl()) {}

MdnsClient::~MdnsClient() = default;

MdnsClient::MdnsClient(MdnsClient&&) noexcept = default;

MdnsClient& MdnsClient::operator=(MdnsClient&&) noexcept = default;

bool MdnsClient::Publish(const MdnsServiceInfo&) {
    // 只有实际完成 DNS-SD 注册后才能报告成功。
    return false;
}

MdnsLookupResult MdnsClient::FindByKey(const std::string&, const std::string&) {
    return {};
}

void MdnsClient::Stop() {}

}  // namespace network
}  // namespace mental1104
