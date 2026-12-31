#include "mental1104/platform/process/run.h"

#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <thread>

extern char** environ;

namespace mental1104::process {
int run(
    const std::vector<std::string>& argv, std::chrono::milliseconds timeout) {
    using namespace std::chrono;
    if (argv.empty() || argv.front().empty() || timeout <= milliseconds::zero())
        throw std::invalid_argument("executable and positive timeout required");
    std::vector<char*> args;
    for (const auto& arg : argv) {
        if (arg.find('\0') != std::string::npos)
            throw std::invalid_argument("NUL in argument");
        args.push_back(const_cast<char*>(arg.c_str()));
    }
    args.push_back(nullptr);
    pid_t child;
    const int error = posix_spawnp(
        &child, args.front(), nullptr, nullptr, args.data(), environ);
    if (error)
        throw std::system_error(error, std::generic_category(), argv.front());

    const auto deadline = steady_clock::now() + timeout;
    for (;;) {
        int status;
        const auto result = waitpid(child, &status, WNOHANG);
        if (result == child) {
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            throw std::runtime_error(argv.front() + " terminated by signal");
        }
        if (result < 0 && errno != EINTR)
            throw std::system_error(errno, std::generic_category(), "waitpid");
        if (steady_clock::now() >= deadline) {
            kill(child, SIGKILL);
            while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
            }
            throw std::runtime_error(argv.front() + " timed out");
        }
        std::this_thread::sleep_for(milliseconds(10));
    }
}
}  // namespace mental1104::process
