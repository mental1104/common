#include "mental1104/web/http_client.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace mental1104 {
namespace web {
bool HttpHeaderLess::operator()(
    const std::string& left, const std::string& right) const {
    return std::lexicographical_compare(left.begin(), left.end(), right.begin(),
        right.end(), [](unsigned char a, unsigned char b) {
            const auto lower = [](unsigned char c) {
                return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
            };
            return lower(a) < lower(b);
        });
}
namespace detail {
HttpRuntime::HttpRuntime()
    : now([] { return HttpClock::now(); }),
      sleep([](std::chrono::milliseconds delay) {
          std::this_thread::sleep_for(delay);
      }) {}

static bool valid_timeout(std::chrono::milliseconds value) {
    return value.count() > 0 &&
           value <= std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::hours(24));
}
void validate_http_config(const HttpClientConfig& config) {
    if (!valid_timeout(config.connect_timeout) ||
        !valid_timeout(config.read_timeout) ||
        !valid_timeout(config.write_timeout) ||
        !valid_timeout(config.request_timeout) ||
        config.ca_file.find('\0') != std::string::npos)
        throw std::invalid_argument(
            "HTTP timeouts must be in 1ms..24h and CA path must not contain "
            "NUL");
}
void validate_retry_policy(const RetryPolicy& policy) {
    ExponentialBackoff check(
        policy.initial_delay, policy.max_delay, policy.factor);
    if (!policy.max_attempts || !valid_timeout(policy.total_budget) ||
        !std::isfinite(policy.jitter_ratio) || policy.jitter_ratio < 0 ||
        policy.jitter_ratio > 1)
        throw std::invalid_argument("invalid HTTP retry policy");
}
const char* http_method(HttpMethod method) {
    switch (method) {
        case HttpMethod::Get:
            return "GET";
        case HttpMethod::Post:
            return "POST";
        case HttpMethod::Put:
            return "PUT";
        case HttpMethod::Patch:
            return "PATCH";
        case HttpMethod::Delete:
            return "DELETE";
        case HttpMethod::Head:
            return "HEAD";
        case HttpMethod::Options:
            return "OPTIONS";
    }
    throw std::invalid_argument("invalid HTTP method");
}
static bool control(const std::string& text) {
    return std::any_of(text.begin(), text.end(),
        [](unsigned char c) { return c < 32 || c == 127; });
}
static void validate_http_request(const HttpRequest& request) {
    http_method(request.method);
    if (request.path.empty() || request.path[0] != '/' ||
        control(request.path) || request.path.find(' ') != std::string::npos ||
        request.path.find('#') != std::string::npos)
        throw std::invalid_argument(
            "HTTP path must be encoded origin-form without fragment");
    for (const auto& header : request.headers) {
        if (request.headers.count(header.first) != 1)
            throw std::invalid_argument("duplicate HTTP request header");
        if (header.first.empty() ||
            std::any_of(header.first.begin(), header.first.end(),
                [](unsigned char c) { return c > 126; }) ||
            control(header.first) || control(header.second) ||
            header.first.find_first_of(" ()<>@,;:\\\"/[]?={}") !=
                std::string::npos)
            throw std::invalid_argument("invalid HTTP header");
        std::string name = header.first;
        std::transform(name.begin(), name.end(), name.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        // 帧定界由 SDK 统一生成，避免两个后端产生不一致或请求走私。
        if (name == "content-length" || name == "transfer-encoding" ||
            name == "host" || name == "connection")
            throw std::invalid_argument(
                "HTTP framing headers are managed by the backend");
    }
}
HttpRequest prepare_http_request(const HttpRequest& request) {
    validate_http_request(request);
    HttpRequest prepared = request;
    if (!prepared.body.empty() &&
        prepared.headers.find("Content-Type") == prepared.headers.end())
        prepared.headers.insert({"Content-Type", "application/octet-stream"});
    return prepared;
}
void validate_http_origin(const std::string& origin) {
    const auto start = origin.compare(0, 7, "http://") == 0    ? 7u
                       : origin.compare(0, 8, "https://") == 0 ? 8u
                                                               : 0u;
    if (!start || origin.size() == start || control(origin) ||
        origin.find_first_of("/@?# ", start) != std::string::npos)
        throw std::invalid_argument(
            "HTTP origin must be scheme://host[:port], without credentials or "
            "path");
    const auto authority = origin.substr(start);
    std::string host, port;
    if (authority[0] == '[') {
        const auto close = authority.find(']');
        if (close == std::string::npos || close == 1 ||
            authority.find(':') > close)
            throw std::invalid_argument("invalid IPv6 HTTP origin");
        host = authority.substr(1, close - 1);
        if (host.find_first_not_of("0123456789abcdefABCDEF:.") !=
            std::string::npos)
            throw std::invalid_argument("invalid IPv6 HTTP origin");
        if (close + 1 < authority.size()) {
            if (authority[close + 1] != ':' || close + 2 == authority.size())
                throw std::invalid_argument("invalid HTTP port");
            port = authority.substr(close + 2);
        }
    } else {
        const auto colon = authority.find(':');
        host = authority.substr(0, colon);
        if (host.empty() || host.find_first_not_of(
                                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRST"
                                "UVWXYZ0123456789.-_") != std::string::npos)
            throw std::invalid_argument("invalid HTTP host");
        if (colon != std::string::npos) {
            port = authority.substr(colon + 1);
            if (port.empty()) throw std::invalid_argument("invalid HTTP port");
        }
    }
    unsigned int number = 0;
    for (unsigned char c : port) {
        if (c < '0' || c > '9' || number > 6553)
            throw std::invalid_argument("invalid HTTP port");
        number = number * 10 + c - '0';
    }
    if (!port.empty() && (number == 0 || number > 65535))
        throw std::invalid_argument("invalid HTTP port");
}
static std::string encode(const std::string& value) {
    const char* hex = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~')
            result += static_cast<char>(c);
        else {
            result += '%';
            result += hex[c >> 4];
            result += hex[c & 15];
        }
    }
    return result;
}
std::string http_target(const HttpRequest& request) {
    std::string target = request.path;
    for (const auto& pair : request.query) {
        target += target.find('?') == std::string::npos ? '?' : '&';
        target += encode(pair.first) + "=" + encode(pair.second);
    }
    return target;
}
bool default_http_retryable(const HttpResult& result) {
    switch (result.error) {
        case HttpError::Connection:
        case HttpError::ConnectTimeout:
        case HttpError::ReadTimeout:
        case HttpError::WriteTimeout:
        case HttpError::RequestTimeout:
            return true;
        case HttpError::None:
            return result.response.status == 408 ||
                   result.response.status == 429 ||
                   result.response.status == 500 ||
                   result.response.status == 502 ||
                   result.response.status == 503 ||
                   result.response.status == 504;
        default:
            return false;
    }
}
HttpResult budget_exceeded(HttpResult result) {
    result.error = HttpError::BudgetExceeded;
    return result;
}
HttpAttemptState::HttpAttemptState(const RetryPolicy& policy,
    const HttpRuntime& runtime, HttpClock::time_point started)
    : policy_(policy),
      runtime_(runtime),
      started_(started),
      backoff_(policy.initial_delay, policy.max_delay, policy.factor),
      random_(std::random_device{}()) {}
std::chrono::milliseconds HttpAttemptState::remaining() const {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        this->runtime_.now() - this->started_);
    if (elapsed >= this->policy_.total_budget)
        return std::chrono::milliseconds(0);
    return this->policy_.total_budget - elapsed;
}
bool HttpAttemptState::wait() {
    const auto delay =
        this->backoff_.next(this->policy_.jitter_ratio, this->random_);
    if (delay >= this->remaining()) return false;
    this->runtime_.sleep(delay);
    return this->remaining().count() > 0;
}
}  // namespace detail
}  // namespace web
}  // namespace mental1104
