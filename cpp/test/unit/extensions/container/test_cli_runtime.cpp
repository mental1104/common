#include <gtest/gtest.h>

#include <stdexcept>

#include "mental1104/extensions/container/cli_runtime.h"

namespace {
using namespace mental1104::container;

TEST(CliRuntime, SelectsOnlyExplicitlySupportedBackends) {
    // 选择后端不启动进程，非法镜像参数在调用 CLI 前被拒绝。
    for (const auto* backend : {"docker", "podman", "apple"}) {
        auto runtime = make_cli_runtime(backend);
        ASSERT_TRUE(runtime);
        EXPECT_THROW(runtime->pull("--help"), std::invalid_argument);
        EXPECT_THROW(runtime->remove("--all"), std::invalid_argument);
    }
    EXPECT_THROW(make_cli_runtime("unknown"), std::invalid_argument);
}
}  // namespace
