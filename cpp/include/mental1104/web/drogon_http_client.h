#pragma once
#include <memory>

#include "mental1104/web/http_client.h"
#include "mental1104/web/http_client_config.h"
#if M1104_HAS_HTTP_DROGON
namespace mental1104 {
namespace web {
/// Drogon >= 1.9.14、Trantor >= 1.5.29（修正 TLS
/// 主机名校验），C++17；构建另需 OpenSSL >= 1.1.1 预检 CA 配置。
/// Drogon 必须以该配套 Trantor 的头和库重新构建，不可只替换 Trantor 动态库。
/// 对象持有独立事件线程，无需启动 drogon::app()。
/// 禁止在任何正在运行的 Trantor 事件循环线程中同步调用，返回
/// Unsupported，避免阻塞循环。 仅支持整体 request_timeout；修改
/// connect/read/write_timeout 抛 invalid_argument， 不把 SDK
/// 不能实现的阶段期限伪装成有效配置。SDK 超时回调依赖循环调度， 阻塞 DNS
/// 或循环停顿可能超限；超时不保证服务端停止处理。 SDK 响应头使用
/// map，重复字段可能已合并；Set-Cookie 从 SDK cookie map 恢复为规范化字段，
/// 同名不同路径的 Cookie 及未知属性无法完整恢复，不适合要求原始头保真的代理。
/// 自定义 ca_file 仅支持 OpenSSL TLS provider，否则构造失败。
/// 不跟随重定向，每次尝试新建 SDK 客户端；HTTPS 无 TLS 支持则构造失败。
class DrogonHttpClient : public HttpClient<DrogonHttpClient> {
public:
    explicit DrogonHttpClient(const std::string& origin,
        const HttpClientConfig& config = HttpClientConfig());
    ~DrogonHttpClient();

private:
    friend class HttpClient<DrogonHttpClient>;
    HttpResult execute_once(const HttpRequest&, std::chrono::milliseconds);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace web
}  // namespace mental1104
#endif
