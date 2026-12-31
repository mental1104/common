#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mental1104::container {
using Arguments = std::vector<std::string>;

struct ContainerSpec {
    std::string image;
    Arguments command;
    std::uint16_t port = 0;
    Arguments ready_command;
};

struct ContainerInfo {
    std::string id;
    std::string image;
    bool running = false;
};

class ContainerRuntime {
public:
    virtual ~ContainerRuntime() = default;
    virtual std::vector<std::string> images() = 0;
    virtual void pull(const std::string& image) = 0;
    virtual std::string create(const ContainerSpec& spec) = 0;
    virtual void start(const std::string& id) = 0;
    virtual ContainerInfo inspect(const std::string& id) = 0;
    virtual std::string logs(const std::string& id, std::size_t tail) = 0;
    virtual void restart(const std::string& id) = 0;
    virtual bool exec(const std::string& id, const Arguments& args,
        std::chrono::milliseconds timeout) = 0;
    virtual void remove(const std::string& id) = 0;
};
}  // namespace mental1104::container
