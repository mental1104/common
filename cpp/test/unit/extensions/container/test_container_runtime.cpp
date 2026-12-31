#include <gtest/gtest.h>

#include <stdexcept>
#include <type_traits>

#include "mental1104/extensions/container/cli_runtime.h"

namespace {
using namespace mental1104::container;
using namespace std::chrono_literals;

template <class Backend>
struct RuntimeTest : testing::Test {
    static constexpr bool apple =
        std::is_same_v<Backend, AppleContainerRuntime>;
    std::string cli = apple ? "container" : "docker";
    std::vector<Arguments> calls;
    std::chrono::milliseconds last_timeout{};
    CliResult reply{0, "", ""};
    CliRunner run = [this](const Arguments& command,
                        std::chrono::milliseconds timeout) {
        calls.push_back(command);
        last_timeout = timeout;
        return reply;
    };
};
using Backends = testing::Types<DockerRuntime, AppleContainerRuntime>;
TYPED_TEST_SUITE(RuntimeTest, Backends);

TYPED_TEST(RuntimeTest, RunsBrokerThroughRuntimeInterface) {
    // 只替换进程执行，两个后端通过同一组公开操作启动、探测和清理服务。
    TypeParam backend(this->run);
    ContainerRuntime& runtime = backend;
    ContainerSpec spec{"broker:1", {"serve", "two words"}, 6650, {"health"}};
    runtime.pull(spec.image);
    this->reply.output = "owned\n";
    const auto id = runtime.create(spec);
    ASSERT_EQ("owned", id);
    runtime.start(id);
    EXPECT_TRUE(runtime.exec(id, spec.ready_command, 2s));
    EXPECT_EQ(2s, this->last_timeout);
    runtime.remove(id);

    // 端口仅发布到本机，带空格的参数保持完整。
    const auto& cli = this->cli;
    EXPECT_EQ(this->calls,
        (std::vector<Arguments>{{cli, "image", "pull", "broker:1"},
            {cli, "create", "--publish", "127.0.0.1:6650:6650", "broker:1",
                "serve", "two words"},
            {cli, "start", id}, {cli, "exec", id, "health"},
            TestFixture::apple
                ? Arguments{cli, "delete", "--force", id}
                : Arguments{cli, "rm", "--force", "--volumes", id}}));
}

TYPED_TEST(RuntimeTest, ConstructionValidatesRunnerWithoutLaunchingCommands) {
    EXPECT_THROW((TypeParam{CliRunner{}}), std::invalid_argument);
    TypeParam runtime(this->run);
    EXPECT_TRUE(this->calls.empty());
}

TYPED_TEST(RuntimeTest, ReadsImagesStateAndLogs) {
    TypeParam runtime(this->run);
    this->reply.output = "broker:1\r\nother:2\n";
    EXPECT_EQ(runtime.images(), (Arguments{"broker:1", "other:2"}));
    EXPECT_EQ(this->calls.back(),
        TestFixture::apple
            ? (Arguments{"container", "image", "list", "--quiet"})
            : (Arguments{"docker", "image", "ls", "--format",
                  "{{.Repository}}:{{.Tag}}"}));
    this->reply.output =
        TestFixture::apple
            ? R"([{"id":"owned","configuration":{"image":{"reference":"broker:1"}},"status":{"state":"running"}}])"
            : R"([{"Id":"owned","Config":{"Image":"broker:1"},"State":{"Running":true}}])";
    const auto info = runtime.inspect("owned");
    EXPECT_EQ("owned", info.id);
    EXPECT_EQ("broker:1", info.image);
    EXPECT_TRUE(info.running);
    this->reply.output = "ready\n";
    EXPECT_EQ("ready\n", runtime.logs("owned", 1));
    EXPECT_EQ(this->calls.back(),
        (Arguments{this->cli, "logs", TestFixture::apple ? "-n" : "--tail", "1",
            "owned"}));
}

TYPED_TEST(RuntimeTest, RestartsExistingContainer) {
    TypeParam runtime(this->run);
    runtime.restart("owned");
    if (TestFixture::apple) {
        EXPECT_EQ(
            this->calls, (std::vector<Arguments>{{"container", "stop", "owned"},
                             {"container", "start", "owned"}}));
    } else {
        EXPECT_EQ(this->calls,
            (std::vector<Arguments>{{"docker", "restart", "owned"}}));
    }
}

TYPED_TEST(RuntimeTest, StopsAfterFailureAndRejectsInvalidOutput) {
    TypeParam runtime(this->run);
    this->reply = {1, "", "failed"};
    EXPECT_THROW(runtime.restart("owned"), std::runtime_error);
    EXPECT_EQ(1u, this->calls.size());
    EXPECT_FALSE(runtime.exec("owned", {"health"}, 1s));
    this->reply = {0, "[{}]", ""};
    EXPECT_THROW(runtime.inspect("owned"), std::runtime_error);
    this->reply.output = "\n";
    EXPECT_THROW(runtime.create({"broker", {}, 6650, {}}), std::runtime_error);
}

TYPED_TEST(RuntimeTest, RejectsOptionsAsResourceNames) {
    TypeParam runtime(this->run);
    EXPECT_THROW(runtime.remove("--all"), std::invalid_argument);
    EXPECT_THROW(runtime.pull("--help"), std::invalid_argument);
    EXPECT_THROW(runtime.exec("owned", {}, 1s), std::invalid_argument);
    EXPECT_TRUE(this->calls.empty());
}
}  // namespace
