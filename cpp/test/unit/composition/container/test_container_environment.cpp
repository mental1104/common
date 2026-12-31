#include <gtest/gtest.h>

#include "mental1104/composition/container/environment.h"

namespace {
using namespace mental1104::container;
using namespace std::chrono_literals;

struct RecordingRuntime final : ContainerRuntime {
    std::vector<std::string> calls;
    bool fail_create = false;
    bool fail_start = false;
    bool ready = true;

    void pull(const std::string& image) override {
        calls.push_back("pull " + image);
    }
    std::string create(const ContainerSpec& spec) override {
        calls.push_back("create " + spec.command.at(0));
        if (fail_create) throw std::runtime_error("conflict");
        return "owned";
    }
    void start(const std::string& id) override {
        calls.push_back("start " + id);
        if (fail_start) throw std::runtime_error("bind failed");
    }
    bool exec(const std::string& id, const Arguments& args,
        std::chrono::milliseconds timeout) override {
        EXPECT_GT(timeout, 0ms);
        calls.push_back("exec " + id + " " + args.at(0));
        return ready;
    }
    void remove(const std::string& id) override {
        calls.push_back("remove " + id);
    }
};

TEST(ContainerEnvironmentTest, PullsCreatesWaitsAndRemovesOnScopeExit) {
    RecordingRuntime runtime;
    // 指定服务启动命令、回环端口和容器内就绪探针。
    ContainerSpec spec{"broker:1", {"serve"}, 6650, {"health"}};
    {
        ContainerEnvironment env(runtime);
        const auto endpoint = env.start(spec, 1s);
        EXPECT_EQ("127.0.0.1", endpoint.host);
        EXPECT_EQ(6650, endpoint.port);
        EXPECT_THROW(env.start(spec, 1s), std::logic_error);
    }
    // 作用域结束时只删除本轮创建的容器。
    EXPECT_EQ(runtime.calls,
        (Arguments{"pull broker:1", "create serve", "start owned",
            "exec owned health", "remove owned"}));
}

TEST(ContainerEnvironmentTest, NeverRemovesOnCreateConflict) {
    RecordingRuntime runtime;
    runtime.fail_create = true;
    ContainerEnvironment env(runtime);
    EXPECT_THROW(env.start({"broker", {"serve"}, 6650, {"health"}}, 1s),
        std::runtime_error);
    env.close();
    EXPECT_EQ(runtime.calls, (Arguments{"pull broker", "create serve"}));
}

TEST(ContainerEnvironmentTest, RollsBackImmediatelyOnStartFailure) {
    RecordingRuntime runtime;
    runtime.fail_start = true;
    ContainerEnvironment env(runtime);
    EXPECT_THROW(env.start({"broker", {"serve"}, 6650, {"health"}}, 1s),
        std::runtime_error);
    EXPECT_EQ(runtime.calls, (Arguments{"pull broker", "create serve",
                                 "start owned", "remove owned"}));
}

TEST(ContainerEnvironmentTest, RunningWithoutReadinessTimesOutAndRollsBack) {
    RecordingRuntime runtime;
    runtime.ready = false;
    ContainerEnvironment env(runtime);
    EXPECT_THROW(env.start({"broker", {"serve"}, 6650, {"health"}}, 20ms),
        std::runtime_error);
    EXPECT_EQ(
        runtime.calls, (Arguments{"pull broker", "create serve", "start owned",
                           "exec owned health", "remove owned"}));
}
}  // namespace
