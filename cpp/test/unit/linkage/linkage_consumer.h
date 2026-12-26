#pragma once

#include <string>

#include "mental1104/composition/logging/log.h"

namespace linkage_test {

/// 独立消费端的可观察结果，不向测试暴露其私有 Key/Hash 或 lambda 类型。
struct Observation {
    std::string normalized;
    int computed;
    bool membership;
    bool parse_ok;
    bool owns_file;
    bool has_random_key;
    int backoff_millis;
    int coroutine_steps;
    bool uses_std_string_view;
};

Observation observe_consumer();

mental1104::LogLevel consumer_log_level();

void write_consumer_log();

}  // namespace linkage_test
