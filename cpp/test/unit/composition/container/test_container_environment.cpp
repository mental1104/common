#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

#include "mental1104/composition/container/environment.h"

namespace {
using namespace mental1104::container;
using namespace std::chrono_literals;

struct RecordingRuntime final : ContainerRuntime {
    std::vector<std::string> calls;
    std::vector<std::string> local_images;
    std::string container_image;
    bool fail_create = false;
    bool fail_start = false;
    bool ready = true;

    std::vector<std::string> images() override {
        calls.push_back("images");
        return local_images;
    }
    void pull(const std::string& image) override {
        calls.push_back("pull " + image);
        local_images.push_back(image);
    }
    std::string create(const ContainerSpec& spec) override {
        calls.push_back("create " + spec.command.at(0));
        if (fail_create) throw std::runtime_error("conflict");
        container_image = spec.image;
        return "owned";
    }
    void start(const std::string& id) override {
        calls.push_back("start " + id);
        if (fail_start) throw std::runtime_error("bind failed");
    }
    ContainerInfo inspect(const std::string& id) override {
        calls.push_back("inspect " + id);
        ContainerInfo info;
        info.id = id;
        info.image = container_image;
        info.running = true;
        return info;
    }
    std::string logs(const std::string& id, std::size_t tail) override {
        calls.push_back("logs " + id + " " + std::to_string(tail));
        return ready ? "listening\nready\n" : "waiting for storage\n";
    }
    void restart(const std::string& id) override {
        calls.push_back("restart " + id);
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
    }
    // 作用域结束时只删除本轮创建的容器。
    EXPECT_EQ(runtime.calls,
        (Arguments{"pull broker:1", "create serve", "start owned",
            "exec owned health", "remove owned"}));
}

TEST(ContainerEnvironmentTest, ListsLocalImagesBeforeAndAfterContainerCleanup) {
    RecordingRuntime runtime;
    ContainerRuntime& engine = runtime;
    runtime.local_images = {"other:1"};

    // 镜像属于运行时。环境退出只回收容器，保留拉取的镜像供下次使用。
    EXPECT_EQ(engine.images(), (std::vector<std::string>{"other:1"}));
    {
        ContainerEnvironment env(engine);
        env.start({"broker:1", {"serve"}, 6650, {"health"}}, 1s);
    }
    EXPECT_EQ(
        engine.images(), (std::vector<std::string>{"other:1", "broker:1"}));
}

TEST(ContainerEnvironmentTest, InspectsOwnedContainerAndReadsRecentLogs) {
    RecordingRuntime runtime;
    ContainerEnvironment env(runtime);
    env.start({"broker:1", {"serve"}, 6650, {"health"}}, 1s);

    // 调用方无需保存容器 ID，按行数读取最近的日志。
    const auto info = env.inspect();
    EXPECT_EQ("owned", info.id);
    EXPECT_EQ("broker:1", info.image);
    EXPECT_TRUE(info.running);
    EXPECT_EQ("listening\nready\n", env.logs(2));
    env.close();
    EXPECT_EQ(
        runtime.calls, (Arguments{"pull broker:1", "create serve",
                           "start owned", "exec owned health", "inspect owned",
                           "logs owned 2", "remove owned"}));
}

TEST(ContainerEnvironmentTest, RestartsInPlaceAndWaitsForReadinessAgain) {
    RecordingRuntime runtime;
    ContainerEnvironment env(runtime);
    const auto first = env.start({"broker:1", {"serve"}, 6650, {"health"}}, 1s);

    // 原地重启，重新通过就绪探针后再返回可连接的地址。
    const auto next = env.restart(1s);
    EXPECT_EQ(first.host, next.host);
    EXPECT_EQ(first.port, next.port);
    env.close();
    EXPECT_EQ(
        runtime.calls, (Arguments{"pull broker:1", "create serve",
                           "start owned", "exec owned health", "restart owned",
                           "exec owned health", "remove owned"}));
}

TEST(ContainerEnvironmentTest, KeepsLogsAvailableAfterRestartTimeout) {
    RecordingRuntime runtime;
    ContainerEnvironment env(runtime);
    env.start({"broker:1", {"serve"}, 6650, {"health"}}, 1s);

    // 已持有的容器重启超时后仍可排障，最终由环境负责回收。
    runtime.ready = false;
    EXPECT_THROW(env.restart(20ms), std::runtime_error);
    EXPECT_EQ("waiting for storage\n", env.logs(1));
    env.close();
    EXPECT_EQ(runtime.calls,
        (Arguments{"pull broker:1", "create serve", "start owned",
            "exec owned health", "restart owned", "exec owned health",
            "logs owned 1", "remove owned"}));
}

TEST(ContainerEnvironmentTest, RejectsCommandsWithoutAnOwnedContainer) {
    RecordingRuntime runtime;
    ContainerEnvironment env(runtime);
    EXPECT_THROW(env.inspect(), std::logic_error);
    EXPECT_THROW(env.logs(10), std::logic_error);
    EXPECT_THROW(env.restart(1s), std::logic_error);
    EXPECT_TRUE(runtime.calls.empty());

    ContainerSpec spec{"broker:1", {"serve"}, 6650, {"health"}};
    env.start(spec, 1s);
    EXPECT_THROW(env.start(spec, 1s), std::logic_error);
    env.close();
    EXPECT_THROW(env.inspect(), std::logic_error);
    EXPECT_THROW(env.logs(10), std::logic_error);
    EXPECT_THROW(env.restart(1s), std::logic_error);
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
