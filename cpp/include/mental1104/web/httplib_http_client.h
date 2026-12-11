#pragma once
#include <memory>

#include "mental1104/web/http_client.h"
#include "mental1104/web/http_client_config.h"
#if M1104_HAS_HTTP_HTTPLIB
namespace mental1104 {
namespace web {
/// cpp-httplib 0.23.x，C++11，OpenSSL 必需；SDK 头仅进入实现文件。
/// TLS 至少 1.2，使用 OpenSSL 验证参数强制 DNS/IP 身份匹配及 SAN 优先规则。
/// 每次尝试使用新连接，关闭跟随重定向和 keep-alive。
/// SDK max_timeout 及各阶段超时受剩余预算限制；DNS/系统调用并非可取消硬期限。
/// SDK 的 Read/Write 错误不区分超时与断开，统一返回 Connection，不推测原因。
/// cpp-httplib 在 TLS 写入后检测到 close_notify 时可能内部重发一次；attempts
/// 统计 execute_once 次数，不是线上发送次数，关闭公共重试也不能禁止此 SDK
/// 行为。
class HttplibHttpClient : public HttpClient<HttplibHttpClient> {
public:
    explicit HttplibHttpClient(const std::string& origin,
        const HttpClientConfig& config = HttpClientConfig());
    ~HttplibHttpClient();

private:
    friend class HttpClient<HttplibHttpClient>;
    HttpResult execute_once(const HttpRequest&, std::chrono::milliseconds);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace web
}  // namespace mental1104
#endif
