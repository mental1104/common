#pragma once

#include <functional>

#include "mental1104/build_config.h"
#include "mental1104/core/container/runtime.h"

#if M1104_HAS_JSON_NLOHMANN || M1104_HAS_JSON_RAPIDJSON || M1104_HAS_JSON_CJSON
namespace mental1104::container {
// 参数包含可执行文件名。启动失败和超时由执行器抛出异常。
struct CliResult {
    int exit_code;
    std::string output;
    std::string error;
};
using CliRunner =
    std::function<CliResult(const Arguments&, std::chrono::milliseconds)>;

class DockerRuntime final : public ContainerRuntime {
public:
    explicit DockerRuntime(CliRunner run);

    std::vector<std::string> images() override;
    void pull(const std::string& image) override;
    std::string create(const ContainerSpec& spec) override;
    void start(const std::string& id) override;
    ContainerInfo inspect(const std::string& id) override;
    std::string logs(const std::string& id, std::size_t tail) override;
    void restart(const std::string& id) override;
    bool exec(const std::string& id, const Arguments& args,
        std::chrono::milliseconds timeout) override;
    void remove(const std::string& id) override;

private:
    CliRunner run_;
};

class AppleContainerRuntime final : public ContainerRuntime {
public:
    explicit AppleContainerRuntime(CliRunner run);

    std::vector<std::string> images() override;
    void pull(const std::string& image) override;
    std::string create(const ContainerSpec& spec) override;
    void start(const std::string& id) override;
    ContainerInfo inspect(const std::string& id) override;
    std::string logs(const std::string& id, std::size_t tail) override;
    void restart(const std::string& id) override;
    bool exec(const std::string& id, const Arguments& args,
        std::chrono::milliseconds timeout) override;
    void remove(const std::string& id) override;

private:
    CliRunner run_;
};

}  // namespace mental1104::container
#endif
