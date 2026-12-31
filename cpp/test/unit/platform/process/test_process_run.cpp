#include <gtest/gtest.h>

#include <system_error>

#include "mental1104/platform/process/run.h"

#ifndef _WIN32
namespace {
using namespace mental1104::process;
using namespace std::chrono_literals;

TEST(ProcessRun, PreservesArgumentBoundariesAndReturnsExitCode) {
    // 参数原样交给子进程，等待退出并回收。
    EXPECT_EQ(0, run({"test", "a b;$HOME", "=", "a b;$HOME"}, 2s));
    EXPECT_EQ(1, run({"test", "left", "=", "right"}, 2s));
}
TEST(ProcessRun, ReportsSpawnFailureAndTimeout) {
    EXPECT_THROW(run({"/no-such-common-program"}, 1s), std::system_error);
    EXPECT_THROW(run({"sleep", "10"}, 30ms), std::runtime_error);
}
}  // namespace
#endif
