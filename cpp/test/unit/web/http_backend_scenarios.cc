#include <gtest/gtest.h>

#include <cstdlib>
#include <memory>

#include "mental1104/extensions/web/drogon_http_client.h"
#include "mental1104/extensions/web/httplib_http_client.h"
#if M1104_HAS_HTTP_DROGON
#include <trantor/net/EventLoop.h>
#include <trantor/net/EventLoopThread.h>

#include <future>
#endif
using namespace mental1104::web;
static std::string env(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}
template <class Client>
class HttpBackend : public testing::Test {};
using Clients = testing::Types<
#if M1104_HAS_HTTP_HTTPLIB
    HttplibHttpClient
#if M1104_HAS_HTTP_DROGON
    ,
#endif
#endif
#if M1104_HAS_HTTP_DROGON
    DrogonHttpClient
#endif
    >;
TYPED_TEST_SUITE(HttpBackend, Clients);
TYPED_TEST(HttpBackend, MinimalCompleteUsage) {
    // 本地服务由 CTest fixture 启动；业务代码只选择客户端类型并启用重试。
    TypeParam client(env("M1104_HTTP_ORIGIN"));
    client.enable_retry();
    const auto response = client.get("/devices");
    ASSERT_EQ(response.error, HttpError::None) << response.message;
    EXPECT_EQ(response.response.status, 200);
    EXPECT_EQ(response.response.body, "GET /devices");
    EXPECT_EQ(response.response.headers.count("set-cookie"), 2u);
    // 同一局部对象可继续发送正文，离开作用域自动释放后端资源。
    const auto result = client.post("/report", "payload");
    EXPECT_EQ(result.error, HttpError::None) << result.message;
    EXPECT_EQ(result.response.body, "payload");
}
TYPED_TEST(HttpBackend, MethodsHeadersQueryAndBinaryBody) {
    TypeParam client(env("M1104_HTTP_ORIGIN"));
    HttpRequest q;
    q.path = "/query?first=1";
    q.query.insert({"space key", "&="});
    q.headers.insert({"X-Test", "value"});
    auto r = client.request(q);
    ASSERT_EQ(r.error, HttpError::None) << r.message;
    EXPECT_EQ(r.response.body, "GET /query?first=1&space%20key=%26%3D");
    EXPECT_EQ(r.response.headers.find("x-test")->second, "value");
    q.path = "/echo";
    q.query.clear();
    q.body = std::string("a\0b", 3);
    for (auto method : {HttpMethod::Post, HttpMethod::Put, HttpMethod::Patch,
             HttpMethod::Delete}) {
        q.method = method;
        r = client.request(q);
        EXPECT_EQ(r.error, HttpError::None) << r.message;
        EXPECT_EQ(r.response.body, q.body);
        EXPECT_EQ(r.response.headers.find("x-content-type")->second,
            "application/octet-stream");
    }
    q.method = HttpMethod::Post;
    q.headers.insert({"Content-Type", "application/custom"});
    r = client.request(q);
    EXPECT_EQ(r.response.headers.find("x-content-type")->second,
        "application/custom");
    EXPECT_EQ(client.head("/").response.body, "");
    EXPECT_EQ(client.options("/").response.body, "OPTIONS /");
}
TYPED_TEST(HttpBackend, HttpStatusRedirectAndRetry) {
    TypeParam client(env("M1104_HTTP_ORIGIN"));
    auto r = client.get("/missing");
    EXPECT_EQ(r.error, HttpError::None);
    EXPECT_EQ(r.response.status, 404);
    r = client.get("/redirect");
    EXPECT_EQ(r.error, HttpError::None);
    EXPECT_EQ(r.response.status, 302);
    EXPECT_EQ(r.attempts, 1u);
    RetryPolicy p;
    p.initial_delay = std::chrono::milliseconds(0);
    p.jitter_ratio = 0;
    client.enable_retry(p);
    r = client.post(
        std::string("/retry?id=") +
            testing::UnitTest::GetInstance()->current_test_info()->type_param(),
        "replayed");
    EXPECT_EQ(r.error, HttpError::None);
    EXPECT_EQ(r.response.status, 200);
    EXPECT_EQ(r.attempts, 2u);
    EXPECT_EQ(r.response.body, "replayed");
}
TYPED_TEST(HttpBackend, TimeoutAndBudget) {
    HttpClientConfig config;
    config.request_timeout = std::chrono::milliseconds(40);
    TypeParam client(env("M1104_HTTP_ORIGIN"), config);
    RetryPolicy p;
    p.total_budget = std::chrono::milliseconds(40);
    client.enable_retry(p);
    const auto result = client.get("/slow");
    EXPECT_EQ(result.error, HttpError::BudgetExceeded) << result.message;
    EXPECT_EQ(result.attempts, 1u);
}
TYPED_TEST(HttpBackend, TlsTrustAndHostnameValidation) {
    TypeParam untrusted(env("M1104_HTTPS_ORIGIN"));
    EXPECT_EQ(untrusted.get("/").error, HttpError::Tls);
    HttpClientConfig config;
    config.ca_file = env("M1104_HTTP_CA");
    TypeParam trusted(env("M1104_HTTPS_ORIGIN"), config);
    const auto result = trusted.get("/tls");
    ASSERT_EQ(result.error, HttpError::None) << result.message;
    EXPECT_EQ(result.response.body, "GET /tls");
    // 同一可信证书不允许用于不匹配的 IP 主机名。
    TypeParam wrong_host(env("M1104_HTTPS_WRONG_HOST"), config);
    EXPECT_EQ(wrong_host.get("/").error, HttpError::Tls);
    // SAN 存在时不得退回匹配 CN；这也是最低 Trantor 版本的安全回归。
    config.ca_file = env("M1104_HTTP_BAD_SAN_CA");
    TypeParam bad_san(env("M1104_HTTPS_BAD_SAN"), config);
    EXPECT_EQ(bad_san.get("/").error, HttpError::Tls);
}
TYPED_TEST(HttpBackend, TransportAndMalformedResponseAreNotHttpStatus) {
    TypeParam client(env("M1104_HTTP_ORIGIN"));
    const auto malformed = client.get("/broken");
    EXPECT_NE(malformed.error, HttpError::None);
    EXPECT_EQ(malformed.response.status, 0);
    TypeParam unavailable("http://127.0.0.1:1");
    const auto failed = unavailable.get("/");
    EXPECT_NE(failed.error, HttpError::None);
    EXPECT_EQ(failed.response.status, 0);
    EXPECT_EQ(failed.attempts, 1u);
}
TYPED_TEST(HttpBackend, Validation) {
    EXPECT_THROW(TypeParam("ftp://localhost"), std::invalid_argument);
    EXPECT_THROW(TypeParam("http://localhost/path"), std::invalid_argument);
    TypeParam client(env("M1104_HTTP_ORIGIN"));
    EXPECT_THROW(client.get("/bad\r\nInjected: true"), std::invalid_argument);
}
#if M1104_HAS_HTTP_DROGON
TEST(DrogonClient, RefusesEventLoopThreadAndPhaseTimeoutConfig) {
    HttpClientConfig config;
    config.connect_timeout = std::chrono::milliseconds(1);
    EXPECT_THROW(
        DrogonHttpClient("http://localhost", config), std::invalid_argument);
    config = HttpClientConfig();
    config.ca_file = "/no-such-common-http-ca.pem";
    EXPECT_THROW(
        DrogonHttpClient("https://localhost", config), std::invalid_argument);
    DrogonHttpClient client(env("M1104_HTTP_ORIGIN"));
    trantor::EventLoopThread thread;
    thread.run();
    std::promise<HttpError> error;
    auto future = error.get_future();
    thread.getLoop()->queueInLoop(
        [&] { error.set_value(client.get("/").error); });
    EXPECT_EQ(future.get(), HttpError::Unsupported);
}
#endif
