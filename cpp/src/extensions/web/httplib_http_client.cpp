#include "mental1104/extensions/web/httplib_http_client.h"

#include <httplib.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <stdexcept>
namespace mental1104 {
namespace web {
struct HttplibHttpClient::Impl {
    std::string origin;
    std::string host;
    explicit Impl(const std::string& value) : origin(value) {
        const auto authority = value.substr(value.find("://") + 3);
        this->host = authority[0] == '['
                         ? authority.substr(1, authority.find(']') - 1)
                         : authority.substr(0, authority.find(':'));
    }
};
HttplibHttpClient::HttplibHttpClient(
    const std::string& origin, const HttpClientConfig& config)
    : HttpClient(config) {
    detail::validate_http_origin(origin);
    this->impl_.reset(new Impl(origin));
}
HttplibHttpClient::~HttplibHttpClient() = default;
HttpResult HttplibHttpClient::execute_once(
    const HttpRequest& request, std::chrono::milliseconds timeout) {
    httplib::Client client(this->impl_->origin);
    client.set_follow_location(false);
    client.set_path_encode(false);
    client.set_keep_alive(false);
    client.enable_server_certificate_verification(true);
    client.enable_server_hostname_verification(true);
    if (this->impl_->origin.compare(0, 8, "https://") == 0) {
        // SDK 0.23 的 CN/SAN fallback 过宽；由 OpenSSL 验证参数追加严格的
        // DNS/IP 身份校验。SDK 仍校验证书链及
        // SSL_get_verify_result，不能绕过它。
        auto* context = client.ssl_context();
        auto* parameters = context ? SSL_CTX_get0_param(context) : nullptr;
        if (!parameters ||
            SSL_CTX_set_min_proto_version(context, TLS1_2_VERSION) != 1 ||
            (X509_VERIFY_PARAM_set1_ip_asc(
                 parameters, this->impl_->host.c_str()) != 1 &&
                X509_VERIFY_PARAM_set1_host(
                    parameters, this->impl_->host.c_str(), 0) != 1)) {
            HttpResult result;
            result.error = HttpError::Tls;
            result.message = "cannot configure TLS peer identity verification";
            return result;
        }
    }
    if (!this->config().ca_file.empty())
        client.set_ca_cert_path(this->config().ca_file);
    client.set_connection_timeout(
        std::min(timeout, this->config().connect_timeout));
    client.set_read_timeout(std::min(timeout, this->config().read_timeout));
    client.set_write_timeout(std::min(timeout, this->config().write_timeout));
    client.set_max_timeout(timeout);
    httplib::Request native;
    native.method = detail::http_method(request.method);
    native.path = detail::http_target(request);
    native.headers.insert(request.headers.begin(), request.headers.end());
    native.body = request.body;
    auto response = client.send(native);
    HttpResult result;
    if (response) {
        result.response.status = response->status;
        result.response.headers.insert(
            response->headers.begin(), response->headers.end());
        result.response.body = response->body;
    } else {
        result.message = httplib::to_string(response.error());
        switch (response.error()) {
            case httplib::Error::ConnectionTimeout:
                result.error = HttpError::ConnectTimeout;
                break;
            case httplib::Error::SSLConnection:
            case httplib::Error::SSLLoadingCerts:
            case httplib::Error::SSLServerVerification:
            case httplib::Error::SSLServerHostnameVerification:
                result.error = HttpError::Tls;
                break;
            case httplib::Error::Connection:
            case httplib::Error::Read:
            case httplib::Error::Write:
                result.error = HttpError::Connection;
                break;
            default:
                result.error = HttpError::Protocol;
                break;
        }
    }
    return result;
}
}  // namespace web
}  // namespace mental1104
