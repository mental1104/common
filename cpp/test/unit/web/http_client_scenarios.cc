#include <gtest/gtest.h>

#include <type_traits>
#include <vector>

#include "mental1104/web/http_client.h"
using namespace mental1104::web;
using Ms = std::chrono::milliseconds;

class FakeHttpClient : public HttpClient<FakeHttpClient> {
public:
    detail::HttpClock::time_point time;
    std::vector<Ms> waits, limits;
    std::vector<HttpRequest> requests;
    std::vector<HttpResult> results;
    Ms elapsed{0};
    Ms sleep_extra{0};
    explicit FakeHttpClient(const HttpClientConfig& config = HttpClientConfig())
        : HttpClient(config, runtime(this)) {}

private:
    friend class HttpClient<FakeHttpClient>;
    static detail::HttpRuntime runtime(FakeHttpClient* client) {
        detail::HttpRuntime value;
        value.now = [client] { return client->time; };
        value.sleep = [client](Ms delay) {
            client->waits.push_back(delay);
            client->time += delay + client->sleep_extra;
        };
        return value;
    }
    HttpResult execute_once(const HttpRequest& request, Ms timeout) {
        this->requests.push_back(request);
        this->limits.push_back(timeout);
        this->time += this->elapsed;
        return this->results.at(
            std::min(this->requests.size() - 1, this->results.size() - 1));
    }
};
static HttpResult status(int code) {
    HttpResult r;
    r.response.status = code;
    r.response.body = "response";
    return r;
}
static HttpResult failure(HttpError error) {
    HttpResult r;
    r.error = error;
    r.message = "original failure";
    return r;
}
static RetryPolicy policy() {
    RetryPolicy p;
    p.jitter_ratio = 0;
    return p;
}

TEST(HttpClient, MinimalCompleteUsage) {
    // 初始化时开启重试，业务只通过公开接口发送请求和读取结果。
    FakeHttpClient client;
    client.results = {failure(HttpError::Connection), status(200)};
    client.enable_retry();
    const auto result = client.post("/report", "device=1");
    ASSERT_EQ(result.error, HttpError::None);
    EXPECT_EQ(result.response.status, 200);
    EXPECT_EQ(result.response.body, "response");
    EXPECT_EQ(result.attempts, 2u);
    // 请求拥有正文，临时失败后的第二次发送可完整重放。
    ASSERT_EQ(client.requests.size(), 2u);
    EXPECT_EQ(client.requests[0].body, client.requests[1].body);
}
TEST(HttpClient, DefaultDisabledAndDisableAgain) {
    FakeHttpClient c;
    c.results = {status(503)};
    EXPECT_EQ(c.get("/").attempts, 1u);
    c.enable_retry(policy());
    EXPECT_EQ(c.get("/").attempts, 3u);
    c.disable_retry();
    EXPECT_EQ(c.get("/").attempts, 1u);
}
TEST(HttpClient, FirstSuccessAndPermanentResultsNeverWait) {
    for (auto r : {status(200), status(404), failure(HttpError::Tls),
             failure(HttpError::Protocol)}) {
        FakeHttpClient c;
        c.results = {r};
        c.enable_retry();
        const auto actual = c.get("/");
        EXPECT_EQ(actual.attempts, 1u);
        EXPECT_TRUE(c.waits.empty());
        EXPECT_EQ(actual.error, r.error);
        EXPECT_EQ(actual.response.status, r.response.status);
    }
}
TEST(HttpClient, LastFailureDoesNotWaitAndPreservesCause) {
    FakeHttpClient c;
    c.results = {failure(HttpError::Connection)};
    c.enable_retry(policy());
    const auto r = c.get("/");
    EXPECT_EQ(r.attempts, 3u);
    ASSERT_EQ(c.waits.size(), 2u);
    EXPECT_EQ(c.waits[0], Ms(100));
    EXPECT_EQ(c.waits[1], Ms(200));
    EXPECT_EQ(r.error, HttpError::Connection);
    EXPECT_EQ(r.message, "original failure");
}
TEST(HttpClient, CustomClassifierAndIndependentBackoff) {
    FakeHttpClient c;
    c.results = {status(404)};
    auto p = policy();
    p.max_attempts = 4;
    p.max_delay = Ms(150);
    p.retryable = [](const HttpResult& r) { return r.response.status == 404; };
    c.enable_retry(p);
    for (int i = 0; i < 2; ++i) EXPECT_EQ(c.get("/").attempts, 4u);
    EXPECT_EQ(c.waits, (std::vector<Ms>{Ms(100), Ms(150), Ms(150), Ms(100),
                           Ms(150), Ms(150)}));
}
TEST(HttpClient, BudgetBeforeWaitPreservesFinalResponse) {
    FakeHttpClient c;
    c.results = {status(503)};
    auto p = policy();
    p.total_budget = Ms(100);
    c.enable_retry(p);
    const auto r = c.get("/");
    EXPECT_EQ(r.error, HttpError::BudgetExceeded);
    EXPECT_EQ(r.last_error, HttpError::None);
    EXPECT_EQ(r.response.status, 503);
    EXPECT_EQ(r.attempts, 1u);
    EXPECT_TRUE(c.waits.empty());
}
TEST(HttpClient, RemainingBudgetPassedToBackendAndLateResultMarked) {
    FakeHttpClient c;
    c.results = {failure(HttpError::ConnectTimeout)};
    auto p = policy();
    p.total_budget = Ms(400);
    c.elapsed = Ms(150);
    c.enable_retry(p);
    const auto r = c.get("/");
    EXPECT_EQ(c.limits, (std::vector<Ms>{Ms(400), Ms(150)}));
    EXPECT_EQ(r.error, HttpError::BudgetExceeded);
    EXPECT_EQ(r.last_error, HttpError::ConnectTimeout);
    EXPECT_EQ(r.message, "original failure");
    EXPECT_EQ(r.attempts, 2u);
}
TEST(HttpClient, JitterBoundsAndExponentialProgression) {
    FakeHttpClient c;
    c.results = {status(503)};
    auto p = policy();
    p.max_attempts = 5;
    p.max_delay = Ms(800);
    p.jitter_ratio = 0.25;
    c.enable_retry(p);
    EXPECT_EQ(c.get("/").attempts, 5u);
    ASSERT_EQ(c.waits.size(), 4u);
    for (std::size_t i = 0; i < 4; ++i) {
        EXPECT_GE(c.waits[i].count(), (100 << i) * 0.75);
        EXPECT_LE(c.waits[i].count(), (100 << i) * 1.25);
    }
}
TEST(HttpClient, ConvenienceMethodsMatchRequest) {
    FakeHttpClient c;
    c.results = {status(201)};
    c.get("/a");
    c.post("/a", "b");
    c.put("/a", "b");
    c.patch("/a", "b");
    c.delete_("/a");
    c.head("/a");
    c.options("/a");
    const HttpMethod methods[] = {HttpMethod::Get, HttpMethod::Post,
        HttpMethod::Put, HttpMethod::Patch, HttpMethod::Delete,
        HttpMethod::Head, HttpMethod::Options};
    for (std::size_t i = 0; i < 7; ++i) {
        HttpRequest q;
        q.method = methods[i];
        q.path = "/a";
        q.body = c.requests[i].body;
        EXPECT_EQ(c.request(q).response.status, 201);
        EXPECT_EQ(c.requests[i].method, c.requests[i + 7].method);
        EXPECT_EQ(c.requests[i].body, c.requests[i + 7].body);
    }
}
TEST(HttpClient, ValidationAndEncoding) {
    FakeHttpClient c;
    auto p = policy();
    p.max_attempts = 0;
    EXPECT_THROW(c.enable_retry(p), std::invalid_argument);
    p = policy();
    p.jitter_ratio = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(c.enable_retry(p), std::invalid_argument);
    p = policy();
    p.total_budget = Ms(0);
    EXPECT_THROW(c.enable_retry(p), std::invalid_argument);
    p = policy();
    p.initial_delay = Ms(-1);
    EXPECT_THROW(c.enable_retry(p), std::invalid_argument);
    HttpRequest q;
    q.path = "/\r\n";
    EXPECT_THROW(c.request(q), std::invalid_argument);
    q.path = "/";
    q.headers.insert({"Content-Length", "4"});
    EXPECT_THROW(c.request(q), std::invalid_argument);
    q.headers.clear();
    q.path = "/x?existing=yes";
    q.query.insert({"a b", "&/中"});
    EXPECT_EQ(detail::http_target(q), "/x?existing=yes&a%20b=%26%2F%E4%B8%AD");
    static_assert(
        !std::is_default_constructible<HttpClient<FakeHttpClient>>::value,
        "base cannot be instantiated");
    static_assert(!std::has_virtual_destructor<FakeHttpClient>::value,
        "CRTP needs no vtable");
}

TEST(HttpClient, RequestTimeoutClampsLargeBudgetAndOversleepStopsNextAttempt) {
    HttpClientConfig config;
    config.request_timeout = Ms(20);
    FakeHttpClient first(config);
    first.results = {status(200)};
    first.enable_retry();
    EXPECT_EQ(first.get("/").error, HttpError::None);
    EXPECT_EQ(first.limits, (std::vector<Ms>{Ms(20)}));
    FakeHttpClient second;
    second.results = {failure(HttpError::Connection)};
    auto p = policy();
    p.total_budget = Ms(200);
    second.sleep_extra = Ms(100);
    second.enable_retry(p);
    auto result = second.get("/");
    EXPECT_EQ(result.error, HttpError::BudgetExceeded);
    EXPECT_EQ(result.attempts, 1u);
    EXPECT_EQ(result.last_error, HttpError::Connection);
    EXPECT_EQ(second.requests.size(), 1u);
}
TEST(HttpClient, DefaultClassificationAndOneAttemptPolicy) {
    for (int code : {408, 429, 500, 502, 503, 504})
        EXPECT_TRUE(detail::default_http_retryable(status(code)));
    for (int code : {200, 301, 400, 401, 404, 501})
        EXPECT_FALSE(detail::default_http_retryable(status(code)));
    FakeHttpClient client;
    client.results = {status(503)};
    auto p = policy();
    p.max_attempts = 1;
    client.enable_retry(p);
    EXPECT_EQ(client.get("/").attempts, 1u);
    EXPECT_TRUE(client.waits.empty());
}
TEST(HttpClient, HeaderLookupAndOriginValidation) {
    HttpHeaders headers;
    headers.insert({"Content-Type", "text/plain"});
    EXPECT_EQ(headers.find("content-type")->second, "text/plain");
    for (const auto* invalid :
        {"http://:80", "http://host:", "http://host:65536", "http://host:abc",
            "http://host:0", "http://user@host", "http://[::1"})
        EXPECT_THROW(
            detail::validate_http_origin(invalid), std::invalid_argument);
    EXPECT_NO_THROW(detail::validate_http_origin("https://[::1]:443"));
    FakeHttpClient client;
    HttpRequest request;
    request.headers.insert({"x-test", "1"});
    request.headers.insert({"X-Test", "2"});
    EXPECT_THROW(client.request(request), std::invalid_argument);
}

TEST(HttpClient, SingleTimeoutIsDistinctFromRetryBudgetAndKeepsResponse) {
    HttpClientConfig config;
    config.request_timeout = Ms(20);
    for (bool retry : {false, true}) {
        FakeHttpClient client(config);
        client.results = {status(200)};
        client.elapsed = Ms(20);
        auto p = policy();
        p.max_attempts = 1;
        if (retry) client.enable_retry(p);
        const auto result = client.get("/");
        EXPECT_EQ(result.error, HttpError::RequestTimeout);
        EXPECT_EQ(result.last_error, HttpError::None);
        EXPECT_EQ(result.response.status, 200);
        EXPECT_EQ(result.attempts, 1u);
    }
}

TEST(HttpClient, InvalidNativeTimeoutRangesAreRejectedBeforeNetwork) {
    HttpClientConfig config;
    config.request_timeout = Ms::max();
    EXPECT_THROW(FakeHttpClient invalid(config), std::invalid_argument);
    config = HttpClientConfig();
    config.read_timeout = Ms(0);
    EXPECT_THROW(FakeHttpClient invalid(config), std::invalid_argument);
    FakeHttpClient client;
    auto p = policy();
    p.total_budget = Ms::max();
    EXPECT_THROW(client.enable_retry(p), std::invalid_argument);
}
