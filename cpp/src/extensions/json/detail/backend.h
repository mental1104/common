#pragma once

/// @file
/// 后端共用的内部契约；只依赖统一接口，不引入 cJSON/RapidJSON 原生类型。
#include "mental1104/extensions/json/access.h"

namespace mental1104 {
/// 共享契约只声明结果类型，访问层无需包含完整的编解码定义。
struct ParseResult;

namespace json_detail {
ParseResult parse_error(const char *message, std::size_t offset = 0);
DumpResult dump_error(const char *message);
JsonOptional<long long> signed_integer(double value);
JsonOptional<unsigned long long> unsigned_integer(double value);
}  // namespace json_detail
}  // namespace mental1104
