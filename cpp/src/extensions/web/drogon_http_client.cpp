#include "mental1104/extensions/web/drogon_http_client.h"

#include <drogon/HttpClient.h>
#include <drogon/utils/Utilities.h>
#include <openssl/ssl.h>
#include <trantor/net/EventLoop.h>
#include <trantor/net/EventLoopThread.h>
#include <trantor/utils/Utilities.h>

#include <stdexcept>
namespace mental1104 {
namespace web {
struct DrogonHttpClient::Impl {
    std::string origin;
    trantor::EventLoopThread thread;
    explicit Impl(const std::string& value) : origin(value) {
        this->thread.run();
    }
};
DrogonHttpClient::DrogonHttpClient(
    const std::string& origin, const HttpClientConfig& config)
    : HttpClient(config) {
    detail::validate_http_origin(origin);
    const HttpClientConfig defaults;
    if (config.connect_timeout != defaults.connect_timeout ||
        config.read_timeout != defaults.read_timeout ||
        config.write_timeout != defaults.write_timeout)
        throw std::invalid_argument(
            "Drogon only supports request_timeout, not phase timeouts");
    if (origin.compare(0, 8, "https://") == 0 && !drogon::utils::supportsTls())
        throw std::invalid_argument("Drogon was built without TLS support");
    if (!config.ca_file.empty()) {
        if (trantor::utils::tlsBackend() != "OpenSSL")
            throw std::invalid_argument(
                "custom CA file requires Trantor OpenSSL provider");
        std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> context(
            SSL_CTX_new(TLS_client_method()), SSL_CTX_free);
        if (!context || SSL_CTX_load_verify_locations(context.get(),
                            config.ca_file.c_str(), nullptr) != 1)
            throw std::invalid_argument("cannot load HTTP CA file");
    }
    this->impl_.reset(new Impl(origin));
}
DrogonHttpClient::~DrogonHttpClient() = default;
HttpResult DrogonHttpClient::execute_once(
    const HttpRequest& request, std::chrono::milliseconds timeout) {
    HttpResult result;
    auto* current_loop = trantor::EventLoop::getEventLoopOfCurrentThread();
    if (current_loop && current_loop->isRunning()) {
        result.error = HttpError::Unsupported;
        result.message = "synchronous HTTP is forbidden on event loop threads";
        return result;
    }
    auto client = drogon::HttpClient::newHttpClient(
        this->impl_->origin, this->impl_->thread.getLoop(), false, true);
    if (!this->config().ca_file.empty())
        client->addSSLConfigs({{"VerifyCAFile", this->config().ca_file}});
    auto native = drogon::HttpRequest::newHttpRequest();
    switch (request.method) {
        case HttpMethod::Get:
            native->setMethod(drogon::Get);
            break;
        case HttpMethod::Post:
            native->setMethod(drogon::Post);
            break;
        case HttpMethod::Put:
            native->setMethod(drogon::Put);
            break;
        case HttpMethod::Patch:
            native->setMethod(drogon::Patch);
            break;
        case HttpMethod::Delete:
            native->setMethod(drogon::Delete);
            break;
        case HttpMethod::Head:
            native->setMethod(drogon::Head);
            break;
        case HttpMethod::Options:
            native->setMethod(drogon::Options);
            break;
    }
    native->setPathEncode(false);
    const auto target = detail::http_target(request);
    native->setPath(target);
    const auto content_type = request.headers.find("Content-Type");
    if (content_type != request.headers.end())
        native->setCustomContentTypeString(content_type->second);
    for (auto header = request.headers.begin(); header != request.headers.end();
         ++header)
        if (header != content_type)
            native->addHeader(header->first, header->second);
    native->setBody(request.body);
    const auto response = client->sendRequest(native, timeout.count() / 1000.0);
    switch (response.first) {
        case drogon::ReqResult::Ok:
            if (!response.second) {
                result.error = HttpError::Protocol;
                break;
            }
            result.response.status =
                static_cast<int>(response.second->statusCode());
            for (const auto& header : response.second->headers())
                result.response.headers.insert(header);
            // Drogon 将 Set-Cookie 从 headers 中移到
            // cookies；恢复其规范化字段。
            for (const auto& cookie : response.second->cookies()) {
                auto line = cookie.second.cookieString();
                const auto colon = line.find(':');
                if (colon != std::string::npos) {
                    line.erase(0, colon + 1);
                    if (!line.empty() && line.front() == ' ') line.erase(0, 1);
                    while (!line.empty() &&
                           (line.back() == '\r' || line.back() == '\n'))
                        line.pop_back();
                    result.response.headers.insert({"Set-Cookie", line});
                }
            }
            result.response.body = std::string(response.second->body());
            break;
        case drogon::ReqResult::Timeout:
            result.error = HttpError::RequestTimeout;
            break;
        case drogon::ReqResult::HandshakeError:
        case drogon::ReqResult::InvalidCertificate:
        case drogon::ReqResult::EncryptionFailure:
            result.error = HttpError::Tls;
            break;
        case drogon::ReqResult::BadServerAddress:
        case drogon::ReqResult::NetworkFailure:
            result.error = HttpError::Connection;
            break;
        default:
            result.error = HttpError::Protocol;
            break;
    }
    if (result.error != HttpError::None)
        result.message = drogon::to_string(response.first);
    return result;
}
}  // namespace web
}  // namespace mental1104
