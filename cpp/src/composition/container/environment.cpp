#include "mental1104/composition/container/environment.h"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <thread>

namespace mental1104::container {
ContainerEnvironment::ContainerEnvironment(ContainerRuntime& runtime)
    : runtime_(runtime) {}

ContainerEnvironment::~ContainerEnvironment() noexcept {
    try {
        close();
    } catch (...) {
        // 显式 close 可以报告删除错误，析构期间不能覆盖原异常。
    }
}

Endpoint ContainerEnvironment::start(
    const ContainerSpec& spec, std::chrono::milliseconds readiness_timeout) {
    using namespace std::chrono;
    if (!id_.empty()) throw std::logic_error("container already owned");
    if (spec.image.empty() || !spec.port || spec.ready_command.empty() ||
        readiness_timeout <= milliseconds::zero())
        throw std::invalid_argument(
            "image, port, probe and positive timeout required");

    runtime_.pull(spec.image);
    id_ = runtime_.create(spec);
    if (id_.empty()) throw std::runtime_error("missing container ID");
    try {
        runtime_.start(id_);
        const auto deadline = steady_clock::now() + readiness_timeout;
        for (;;) {
            const auto now = steady_clock::now();
            if (now >= deadline)
                throw std::runtime_error("container readiness timeout: " + id_);
            if (runtime_.exec(id_, spec.ready_command,
                    ceil<milliseconds>(deadline - now)) &&
                steady_clock::now() < deadline)
                return {"127.0.0.1", spec.port};
            std::this_thread::sleep_until(
                std::min(deadline, steady_clock::now() + milliseconds(250)));
        }
    } catch (...) {
        const auto startup_error = std::current_exception();
        try {
            close();
        } catch (const std::exception& cleanup) {
            const std::string message =
                "rollback failed for " + id_ + ": " + cleanup.what();
            try {
                std::rethrow_exception(startup_error);
            } catch (...) {
                std::throw_with_nested(std::runtime_error(message));
            }
        }
        throw;
    }
}

void ContainerEnvironment::close() {
    if (id_.empty()) return;
    runtime_.remove(id_);
    id_.clear();
}
}  // namespace mental1104::container
