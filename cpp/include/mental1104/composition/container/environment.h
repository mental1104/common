#pragma once

#include "mental1104/core/container/runtime.h"

namespace mental1104::container {
// 借用的运行时需比环境长寿。一次持有一个容器，显式 close 可报告清理错误。
class ContainerEnvironment {
public:
    explicit ContainerEnvironment(ContainerRuntime& runtime);
    ~ContainerEnvironment() noexcept;
    ContainerEnvironment(const ContainerEnvironment&) = delete;
    ContainerEnvironment& operator=(const ContainerEnvironment&) = delete;

    Endpoint start(
        const ContainerSpec& spec, std::chrono::milliseconds readiness_timeout);
    void close();

private:
    ContainerRuntime& runtime_;
    std::string id_;
};
}  // namespace mental1104::container
