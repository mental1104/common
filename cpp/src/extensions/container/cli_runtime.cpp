#include "mental1104/extensions/container/cli_runtime.h"

#include <sstream>
#include <stdexcept>
#include <utility>

#include "mental1104/extensions/json/codec.h"

namespace mental1104::container {
namespace {
using namespace std::chrono_literals;

const std::string& resource(const std::string& value) {
    if (value.empty() || value.front() == '-' ||
        value.find_first_of(" \t\r\n\0", 0, 5) != std::string::npos)
        throw std::invalid_argument("invalid container ID or image");
    return value;
}

std::string checked(const CliRunner& run, const Arguments& args,
    std::chrono::milliseconds timeout = 60s, bool include_stderr = false) {
    auto result = run(args, timeout);
    if (result.exit_code != 0)
        throw std::runtime_error(args.front() + " " + args.at(1) + " exited " +
                                 std::to_string(result.exit_code) + ": " +
                                 result.error);
    if (include_stderr) result.output += result.error;
    return result.output;
}

Arguments image_lines(const std::string& output) {
    Arguments images;
    std::istringstream stream(output);
    for (std::string line; std::getline(stream, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line != "<none>:<none>") images.push_back(line);
    }
    return images;
}

std::string create_container(
    const CliRunner& run, const std::string& cli, const ContainerSpec& spec) {
    if (!spec.port) throw std::invalid_argument("missing published port");
    const auto port = std::to_string(spec.port);
    Arguments command{cli, "create", "--publish",
        "127.0.0.1:" + port + ":" + port, resource(spec.image)};
    command.insert(command.end(), spec.command.begin(), spec.command.end());
    auto id = checked(run, command);
    while (!id.empty() && (id.back() == '\n' || id.back() == '\r'))
        id.pop_back();
    if (id.empty() || id.front() == '-' ||
        id.find_first_of(" \t\r\n\0", 0, 5) != std::string::npos)
        throw std::runtime_error(
            cli + " create returned an invalid container ID");
    return id;
}

bool probe(const CliRunner& run, const std::string& cli, const std::string& id,
    const Arguments& args, std::chrono::milliseconds timeout) {
    if (args.empty() || args.front().empty() || timeout <= 0ms)
        throw std::invalid_argument("command and positive timeout required");
    Arguments command{cli, "exec", resource(id)};
    command.insert(command.end(), args.begin(), args.end());
    return run(command, timeout).exit_code == 0;
}

ParseResult parse_info(const std::string& output) {
#if M1104_HAS_JSON_NLOHMANN
    constexpr auto parser = JsonParser::NlohmannJSON;
#elif M1104_HAS_JSON_RAPIDJSON
    constexpr auto parser = JsonParser::RapidJSON;
#else
    constexpr auto parser = JsonParser::CJSON;
#endif
    auto doc = load_json(output, parser);
    if (!doc || !doc.get().is_array() || doc.get().size() != 1)
        throw std::runtime_error("inspect expected a single container");
    return doc;
}
}  // namespace

DockerRuntime::DockerRuntime(CliRunner run) : run_(std::move(run)) {
    if (!run_) throw std::invalid_argument("missing Docker runner");
}
Arguments DockerRuntime::images() {
    return image_lines(checked(run_,
        {"docker", "image", "ls", "--format", "{{.Repository}}:{{.Tag}}"}));
}
void DockerRuntime::pull(const std::string& image) {
    checked(run_, {"docker", "image", "pull", resource(image)}, 10min);
}
std::string DockerRuntime::create(const ContainerSpec& spec) {
    return create_container(run_, "docker", spec);
}
void DockerRuntime::start(const std::string& id) {
    checked(run_, {"docker", "start", resource(id)});
}
ContainerInfo DockerRuntime::inspect(const std::string& id) {
    const auto doc = parse_info(
        checked(run_, {"docker", "container", "inspect", resource(id)}));
    const auto item = doc.get().at(0);
    auto name = item.get("Id").as_string_copy();
    auto image = item.get({"Config", "Image"}).as_string_copy();
    auto running = item.get({"State", "Running"});
    if (name.empty() || image.empty() || !running.is_bool())
        throw std::runtime_error("invalid Docker inspect response");
    return {std::move(name), std::move(image), running.as_bool()};
}
std::string DockerRuntime::logs(const std::string& id, std::size_t tail) {
    // Docker 将容器的标准错误单独输出，分流捕获时追加到标准输出之后。
    return checked(run_,
        {"docker", "logs", "--tail", std::to_string(tail), resource(id)}, 60s,
        true);
}
void DockerRuntime::restart(const std::string& id) {
    checked(run_, {"docker", "restart", resource(id)});
}
bool DockerRuntime::exec(const std::string& id, const Arguments& args,
    std::chrono::milliseconds timeout) {
    return probe(run_, "docker", id, args, timeout);
}
void DockerRuntime::remove(const std::string& id) {
    checked(run_, {"docker", "rm", "--force", "--volumes", resource(id)});
}

AppleContainerRuntime::AppleContainerRuntime(CliRunner run)
    : run_(std::move(run)) {
    if (!run_) throw std::invalid_argument("missing Apple Container runner");
}
Arguments AppleContainerRuntime::images() {
    return image_lines(
        checked(run_, {"container", "image", "list", "--quiet"}));
}
void AppleContainerRuntime::pull(const std::string& image) {
    checked(run_, {"container", "image", "pull", resource(image)}, 10min);
}
std::string AppleContainerRuntime::create(const ContainerSpec& spec) {
    return create_container(run_, "container", spec);
}
void AppleContainerRuntime::start(const std::string& id) {
    checked(run_, {"container", "start", resource(id)});
}
ContainerInfo AppleContainerRuntime::inspect(const std::string& id) {
    const auto doc =
        parse_info(checked(run_, {"container", "inspect", resource(id)}));
    const auto item = doc.get().at(0);
    auto name = item.get("id").as_string_copy();
    auto image =
        item.get({"configuration", "image", "reference"}).as_string_copy();
    auto state = item.get({"status", "state"}).as_string_copy();
    if (name.empty() || image.empty() || state.empty())
        throw std::runtime_error("invalid Apple Container inspect response");
    return {std::move(name), std::move(image), state == "running"};
}
std::string AppleContainerRuntime::logs(
    const std::string& id, std::size_t tail) {
    return checked(
        run_, {"container", "logs", "-n", std::to_string(tail), resource(id)});
}
void AppleContainerRuntime::restart(const std::string& id) {
    checked(run_, {"container", "stop", resource(id)});
    start(id);
}
bool AppleContainerRuntime::exec(const std::string& id, const Arguments& args,
    std::chrono::milliseconds timeout) {
    return probe(run_, "container", id, args, timeout);
}
void AppleContainerRuntime::remove(const std::string& id) {
    checked(run_, {"container", "delete", "--force", resource(id)});
}
}  // namespace mental1104::container
