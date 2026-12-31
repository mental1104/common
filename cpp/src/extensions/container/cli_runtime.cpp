#include "mental1104/extensions/container/cli_runtime.h"

#include <random>
#include <stdexcept>

#include "mental1104/platform/process/run.h"

namespace mental1104::container {
namespace {
using namespace std::chrono_literals;

class CliRuntime final : public ContainerRuntime {
public:
    explicit CliRuntime(const std::string& backend)
        : cli_(backend == "apple" ? "container" : backend) {
        if (backend != "apple" && backend != "docker" && backend != "podman")
            throw std::invalid_argument(
                "unsupported container runtime: " + backend);
    }

    void pull(const std::string& image) override {
        if (image.empty() || image.front() == '-')
            throw std::invalid_argument("invalid image");
        check({cli_, "image", "pull", image}, 10min);
    }

    std::string create(const ContainerSpec& spec) override {
        if (spec.image.empty() || spec.image.front() == '-' || !spec.port)
            throw std::invalid_argument("invalid image or port");
        std::random_device random;
        std::string name = "m1104-";
        for (int i = 0; i < 4; ++i) name += std::to_string(random());
        const auto port = std::to_string(spec.port);
        Arguments args{cli_, "create", "--name", name, "--publish",
            "127.0.0.1:" + port + ":" + port};
        if (spec.memory_mib)
            args.insert(args.end(),
                {"--memory", std::to_string(spec.memory_mib) + "M"});
        args.push_back(spec.image);
        args.insert(args.end(), spec.command.begin(), spec.command.end());
        check(args, 2min);
        return name;
    }

    void start(const std::string& id) override {
        validate_id(id);
        check({cli_, "start", id}, 2min);
    }

    bool exec(const std::string& id, const Arguments& args,
        std::chrono::milliseconds timeout) override {
        validate_id(id);
        Arguments command{cli_, "exec", id};
        command.insert(command.end(), args.begin(), args.end());
        return process::run(command, timeout) == 0;
    }

    void remove(const std::string& id) override {
        validate_id(id);
        if (cli_ == "container")
            check({cli_, "delete", "--force", id}, 60s);
        else
            check({cli_, "rm", "--force", "--volumes", id}, 60s);
    }

private:
    static void validate_id(const std::string& id) {
        if (id.empty() || id.front() == '-')
            throw std::invalid_argument("invalid container ID");
    }

    static void check(
        const Arguments& args, std::chrono::milliseconds timeout) {
        const auto status = process::run(args, timeout);
        if (status) {
            const auto action = args[1] == "image" ? "image pull" : args[1];
            throw std::runtime_error(
                args[0] + " " + action + " exited " + std::to_string(status));
        }
    }

    std::string cli_;
};
}  // namespace
std::unique_ptr<ContainerRuntime> make_cli_runtime(const std::string& backend) {
    return std::make_unique<CliRuntime>(backend);
}
}  // namespace mental1104::container
