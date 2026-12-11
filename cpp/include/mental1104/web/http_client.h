#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <random>
#include <string>

#include "mental1104/concurrency/exponential_backoff.h"

namespace mental1104 {
namespace web {

enum class HttpMethod { Get, Post, Put, Patch, Delete, Head, Options };
/// 字段名按 ASCII 大小写无关比较，响应值可重复。
struct HttpHeaderLess {
    bool operator()(const std::string& left, const std::string& right) const;
};
using HttpHeaders = std::multimap<std::string, std::string, HttpHeaderLess>;
struct HttpRequest {
    HttpMethod method = HttpMethod::Get;
    // 已编码的 origin-form 路径，可包含查询串；query
    // 中的原始键值另作百分号编码。
    std::string path = "/";
    std::multimap<std::string, std::string> query;
    // 请求字段名必须唯一（大小写无关），避免后端对重复字段作不同解释。
    HttpHeaders headers;
    // 非空正文未指定 Content-Type 时统一使用 application/octet-stream。
    std::string body;
};
struct HttpResponse {
    int status = 0;
    HttpHeaders headers;
    std::string body;
};
enum class HttpError {
    None,
    Connection,
    ConnectTimeout,
    ReadTimeout,
    WriteTimeout,
    RequestTimeout,
    Tls,
    Protocol,
    Unsupported,
    BudgetExceeded
};
struct HttpResult {
    HttpResponse response;
    // HTTP 非 2xx 本身不是传输失败，仍为 None。
    HttpError error = HttpError::None;
    // 始终保留原始后端错误；单次超时或预算耗尽后仍保留最后的响应和诊断。
    HttpError last_error = HttpError::None;
    std::string message;
    std::size_t attempts = 0;
    bool has_response() const { return this->response.status != 0; }
};
struct HttpClientConfig {
    // 阶段及单次超时范围均为 1ms..24h，避免 SDK 原生时长转换溢出。
    std::chrono::milliseconds connect_timeout{2000};
    std::chrono::milliseconds read_timeout{5000};
    std::chrono::milliseconds write_timeout{5000};
    std::chrono::milliseconds request_timeout{10000};
    // 空值使用系统 CA；HTTPS 始终校验证书和主机名，无跳过校验的选项。
    std::string ca_file;
};
struct RetryPolicy {
    // 次数含首次。默认仅在 enable_retry() 后生效，所有方法均可重放。
    std::size_t max_attempts = 3;
    std::chrono::milliseconds initial_delay{100};
    std::chrono::milliseconds max_delay{1000};
    int factor = 2;
    double jitter_ratio = 0.2;
    // 总体预算范围为 1ms..24h，包含所有尝试及等待。
    std::chrono::milliseconds total_budget{30000};
    // 空值采用默认分类：连接/超时及 408、429、500、502、503、504。
    // 分类函数异常原样传播；调用方自行决定幂等性及重复发送的副作用。
    std::function<bool(const HttpResult&)> retryable;
};
namespace detail {
using HttpClock = std::chrono::steady_clock;
// 仅供派生测试类注入时钟；普通业务无需配置。不得从回调重入客户端。
struct HttpRuntime {
    std::function<HttpClock::time_point()> now;
    std::function<void(std::chrono::milliseconds)> sleep;
    HttpRuntime();
};
void validate_http_config(const HttpClientConfig& config);
void validate_retry_policy(const RetryPolicy& policy);
HttpRequest prepare_http_request(const HttpRequest& request);
void validate_http_origin(const std::string& origin);
std::string http_target(const HttpRequest& request);
const char* http_method(HttpMethod method);
bool default_http_retryable(const HttpResult& result);
HttpResult budget_exceeded(HttpResult result);
class HttpAttemptState {
public:
    HttpAttemptState(const RetryPolicy& policy, const HttpRuntime& runtime,
        HttpClock::time_point started);
    std::chrono::milliseconds remaining() const;
    bool wait();

private:
    const RetryPolicy& policy_;
    const HttpRuntime& runtime_;
    HttpClock::time_point started_;
    ExponentialBackoff backoff_;
    std::mt19937 random_;
};
}  // namespace detail

/// 同步 CRTP 入口，无虚表、工厂或后端类型擦除；派生类 friend 本基类并私有实现
/// execute_once(request, timeout)。timeout 是单次上限和剩余预算的较小值。
/// 每个对象的请求、配置修改和销毁必须由调用方串行化；不同对象可并行使用。
/// 退避不持有 SDK 锁，每次逻辑请求独立维护序列，请求体以拥有的 string 重放。
/// 预算以 steady_clock 计算；SDK/DNS/OS 阻塞可能超时返回，不能保证硬实时期限。
/// 不跟随重定向；SDK 内部重发限制见后端声明，传输失败不证明服务端未执行请求。
/// 非法配置和请求抛 invalid_argument；分配及用户分类回调异常原样传播。
template <class Derived>
class HttpClient {
public:
    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;
    void enable_retry() { this->enable_retry(RetryPolicy()); }
    void enable_retry(const RetryPolicy& policy) {
        detail::validate_retry_policy(policy);
        this->policy_ = policy;
        this->retry_enabled_ = true;
    }
    void disable_retry() { this->retry_enabled_ = false; }
    HttpResult request(const HttpRequest& request) {
        const auto started = this->runtime_.now();
        const auto prepared = detail::prepare_http_request(request);
        // 关闭重试时没有总体重试预算，单次超时单独报告为 RequestTimeout。
        if (!this->retry_enabled_) {
            auto result =
                this->execute_attempt(prepared, this->config_.request_timeout);
            result.attempts = 1;
            return result;
        }
        const RetryPolicy policy = this->policy_;
        detail::HttpAttemptState state(policy, this->runtime_, started);
        HttpResult result;
        for (std::size_t attempt = 0; attempt < policy.max_attempts;
            ++attempt) {
            const auto remaining = state.remaining();
            if (remaining.count() <= 0) return detail::budget_exceeded(result);
            result = this->execute_attempt(
                prepared, remaining < this->config_.request_timeout
                              ? remaining
                              : this->config_.request_timeout);
            result.attempts = attempt + 1;
            if (state.remaining().count() <= 0)
                return detail::budget_exceeded(result);
            if (attempt + 1 == policy.max_attempts) return result;
            if (!(policy.retryable ? policy.retryable(result)
                                   : detail::default_http_retryable(result)))
                return result;
            if (!state.wait()) return detail::budget_exceeded(result);
        }
        return result;
    }
    HttpResult get(const std::string& path) {
        return this->send(HttpMethod::Get, path, "");
    }
    HttpResult head(const std::string& path) {
        return this->send(HttpMethod::Head, path, "");
    }
    HttpResult options(const std::string& path) {
        return this->send(HttpMethod::Options, path, "");
    }
    HttpResult post(const std::string& path, const std::string& body) {
        return this->send(HttpMethod::Post, path, body);
    }
    HttpResult put(const std::string& path, const std::string& body) {
        return this->send(HttpMethod::Put, path, body);
    }
    HttpResult patch(const std::string& path, const std::string& body) {
        return this->send(HttpMethod::Patch, path, body);
    }
    HttpResult delete_(const std::string& path) {
        return this->send(HttpMethod::Delete, path, "");
    }

protected:
    // 禁止经基类删除完整对象。
    ~HttpClient() = default;
    const HttpClientConfig& config() const { return this->config_; }

private:
    friend Derived;
    explicit HttpClient(const HttpClientConfig& config = HttpClientConfig(),
        const detail::HttpRuntime& runtime = detail::HttpRuntime())
        : config_(config), runtime_(runtime), retry_enabled_(false) {
        detail::validate_http_config(config);
    }
    HttpResult execute_attempt(
        const HttpRequest& request, std::chrono::milliseconds timeout) {
        const auto began = this->runtime_.now();
        auto result =
            static_cast<Derived&>(*this).execute_once(request, timeout);
        result.last_error = result.error;
        // SDK 不能取消的阻塞可能超限；返回时仍明确区分单次超时与总体预算。
        if (std::chrono::duration_cast<std::chrono::milliseconds>(
                this->runtime_.now() - began) >= timeout) {
            result.error = HttpError::RequestTimeout;
        }
        return result;
    }
    HttpResult send(
        HttpMethod method, const std::string& path, const std::string& body) {
        HttpRequest request;
        request.method = method;
        request.path = path;
        request.body = body;
        return this->request(request);
    }
    HttpClientConfig config_;
    detail::HttpRuntime runtime_;
    RetryPolicy policy_;
    bool retry_enabled_;
};
}  // namespace web
}  // namespace mental1104
