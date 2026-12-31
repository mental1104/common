#pragma once

#include <memory>

#include "mental1104/composition/container/environment.h"

namespace mental1104::container {
std::unique_ptr<ContainerRuntime> make_cli_runtime(const std::string& backend);
}  // namespace mental1104::container
