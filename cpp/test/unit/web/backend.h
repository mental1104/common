#pragma once

#include "mental1104/web/server.h"

namespace web_test {
/// 每个测试程序链接一个后端接入文件；场景只通过公共 Server 使用它。
struct Backend {
    const char *name;
    bool (*create)(const mental1104::web::ServerOptions &,
        std::unique_ptr<mental1104::web::Server> &) noexcept;
    bool tls;
};

const Backend &backend();
}  // namespace web_test
