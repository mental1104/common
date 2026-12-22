#pragma once

#include "mental1104/web/server.h"

namespace mental1104 {
namespace web {

bool make_drogon_server(
    const ServerOptions &options, std::unique_ptr<Server> &server) noexcept;

}  // namespace web
}  // namespace mental1104
