#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace mental1104::container {
using Arguments = std::vector<std::string>;

// 单个本机服务，容器 TCP 端口按原端口发布到 127.0.0.1。
struct ContainerSpec {
    std::string image;
    Arguments command;
    std::uint16_t port = 0;
    Arguments ready_command;
    std::uint32_t memory_mib = 0;
};

struct Endpoint {
    std::string host;
    std::uint16_t port;
};

// create 成功返回独占标识；remove 强制释放该容器。exec 以零退出码表示就绪。
class ContainerRuntime {
public:
    virtual ~ContainerRuntime() = default;
    virtual void pull(const std::string& image) = 0;
    virtual std::string create(const ContainerSpec& spec) = 0;
    virtual void start(const std::string& id) = 0;
    virtual bool exec(const std::string& id, const Arguments& args,
        std::chrono::milliseconds timeout) = 0;
    virtual void remove(const std::string& id) = 0;
};
}  // namespace mental1104::container
