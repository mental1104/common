#include <cassert>

#include "mental1104/extensions/web/drogon_http_client.h"
#include "mental1104/extensions/web/httplib_http_client.h"
#include "mental1104/web/http_client.h"
// 无 SDK include 或 target 宏，按库配置标准独立编译及链接模板。
class Fake : public mental1104::web::HttpClient<Fake> {
    friend class mental1104::web::HttpClient<Fake>;
    mental1104::web::HttpResult execute_once(
        const mental1104::web::HttpRequest& request,
        std::chrono::milliseconds timeout) {
        assert(timeout.count() > 0);
        mental1104::web::HttpResult result;
        result.response.status = 200;
        result.response.body = request.body;
        return result;
    }

public:
    Fake() = default;
};
int main() {
    // 初始化、启用重试、请求和结果验证，生命周期由局部对象管理。
#if M1104_HAS_HTTP_HTTPLIB
    mental1104::web::HttplibHttpClient httplib("http://localhost");
    httplib.enable_retry();
    httplib.disable_retry();
#endif
#if M1104_HAS_HTTP_DROGON
    mental1104::web::DrogonHttpClient drogon("http://localhost");
    drogon.enable_retry();
    drogon.disable_retry();
#endif
    Fake client;
    client.enable_retry();
    const auto result = client.post("/report", "payload");
    return result.error == mental1104::web::HttpError::None &&
                   result.response.status == 200 &&
                   result.response.body == "payload" && result.attempts == 1
               ? 0
               : 1;
}
