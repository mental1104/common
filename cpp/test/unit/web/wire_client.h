#pragma once

#include "mental1104/web/server.h"

namespace web_test {
/// 从真实网络读取的响应，独立于所有被测服务端 SDK。
struct WireResponse {
    unsigned status;
    std::string body;
    std::vector<mental1104::web::Header> headers;
    std::string header(const std::string &name) const;
};

WireResponse request(const mental1104::web::Endpoint &endpoint,
    mental1104::web::Method method, const std::string &path,
    const std::string &body = {},
    const std::vector<mental1104::web::Header> &headers = {}, bool tls = false);

/// 测试拥有的 WebSocket 客户端；所有网络操作有截止时间，禁止跨线程并发调用。
class WireSocket {
public:
    WireSocket();
    ~WireSocket();
    WireSocket(const WireSocket &) = delete;
    WireSocket &operator=(const WireSocket &) = delete;
    void connect(const mental1104::web::Endpoint &endpoint,
        const std::string &path,
        const std::vector<mental1104::web::Header> &headers = {});
    void send(const mental1104::web::Message &message);
    std::optional<mental1104::web::Message> receive();
    void disconnect();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
}  // namespace web_test
