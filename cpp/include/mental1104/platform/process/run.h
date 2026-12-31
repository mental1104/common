#pragma once
#ifndef _WIN32
#include <chrono>
#include <string>
#include <vector>

namespace mental1104::process {
int run(
    const std::vector<std::string>& argv, std::chrono::milliseconds timeout);
}
#endif
