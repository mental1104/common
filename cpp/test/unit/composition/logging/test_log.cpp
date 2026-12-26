#include <gtest/gtest.h>

#include <algorithm>
#include <forward_list>
#include <list>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "mental1104/composition/logging/adapters/cache_printer.h"
#include "mental1104/composition/logging/log.h"
#include "mental1104/core/cache/cache.h"
#include "mental1104/platform/c_api/c_api_raii.h"

using mental1104::make_cache;
using mental1104::make_lfu_cache;
using mental1104::make_lru_cache;

TEST(LogTest, WriteMessagesThroughPublicApi) {
    const auto previous = mental1104::get_log_level();
    auto restore = mental1104::make_scope_exit(
        [previous] { mental1104::set_log_level(previous); });
    mental1104::set_log_level(mental1104::LogLevel::Info);

    // 同时捕获两条输出流，兼容 spdlog 以及 stdout/stderr 回退后端。
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    mental1104::log.info("ready: ", 1);
    mental1104::log.warningf("retry=%d", 3);
    mental1104::log.warning("cache is full");
    mental1104::log.errorf("code=%d", 500);
    mental1104::log.debug("filtered-message");
    const auto error_output = testing::internal::GetCapturedStderr();
    const auto output = testing::internal::GetCapturedStdout() + error_output;

    EXPECT_NE(std::string::npos, output.find("ready: 1"));
    EXPECT_NE(std::string::npos, output.find("retry=3"));
    EXPECT_NE(std::string::npos, output.find("cache is full"));
    EXPECT_NE(std::string::npos, output.find("code=500"));
    EXPECT_EQ(std::string::npos, output.find("filtered-message"));
    EXPECT_EQ(mental1104::LogLevel::Info, mental1104::get_log_level());
}

TEST(LogTest, LevelMethodsAndMacrosUseSharedFilter) {
    using mental1104::LogLevel;
    const auto previous = mental1104::get_log_level();
    auto restore = mental1104::make_scope_exit(
        [previous] { mental1104::set_log_level(previous); });
    for (const auto threshold :
        {LogLevel::Debug, LogLevel::Info, LogLevel::Warning, LogLevel::Error}) {
        SCOPED_TRACE(static_cast<int>(threshold));
        mental1104::set_log_level(threshold);
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        mental1104::log.debug("method-debug-raw");
        mental1104::log.info("method-info-raw");
        mental1104::log.warning("method-warning-raw");
        mental1104::log.error("method-error-raw");
        mental1104::log.debugf("method-debug-format=%d", 7);
        mental1104::log.infof("method-info-format=%d", 7);
        mental1104::log.warningf("method-warning-format=%d", 7);
        mental1104::log.errorf("method-error-format=%d", 7);
        M1104_LOG_DEBUG("macro-debug-raw");
        M1104_LOG_INFO("macro-info-raw");
        M1104_LOG_WARNING("macro-warning-raw");
        M1104_LOG_ERROR("macro-error-raw");
        M1104_LOG_DEBUGF("macro-debug-format=%d", 7);
        M1104_LOG_INFOF("macro-info-format=%d", 7);
        M1104_LOG_WARNINGF("macro-warning-format=%d", 7);
        M1104_LOG_ERRORF("macro-error-format=%d", 7);
        const auto errors = testing::internal::GetCapturedStderr();
        const auto output = testing::internal::GetCapturedStdout() + errors;

        // 每个阈值下独立核对等级绑定，防止某个方法错误地转发成另一个等级。
        for (const std::string source : {"method-", "macro-"}) {
            for (const std::string kind : {"-raw", "-format=7"}) {
                EXPECT_EQ(threshold == LogLevel::Debug,
                    output.find(source + "debug" + kind) != std::string::npos);
                EXPECT_EQ(
                    threshold == LogLevel::Debug || threshold == LogLevel::Info,
                    output.find(source + "info" + kind) != std::string::npos);
                EXPECT_EQ(threshold != LogLevel::Error,
                    output.find(source + "warning" + kind) !=
                        std::string::npos);
                EXPECT_NE(
                    std::string::npos, output.find(source + "error" + kind));
            }
        }
    }
}

TEST(LogTest, PlainAndFormattedMethodsStayDistinct) {
    const auto previous = mental1104::get_log_level();
    auto restore = mental1104::make_scope_exit(
        [previous] { mental1104::set_log_level(previous); });
    mental1104::set_log_level(mental1104::LogLevel::Info);
    testing::internal::CaptureStdout();
    mental1104::log.info("literal %d {} ", 7);
    mental1104::log.infof("formatted=%d", 7);
    M1104_LOG_INFOF("zero-argument-format");
    EXPECT_NO_THROW(mental1104::log.debugf("{", 7));
    const auto output = testing::internal::GetCapturedStdout();
    EXPECT_NE(std::string::npos, output.find("literal %d {} 7"));
    EXPECT_NE(std::string::npos, output.find("formatted=7"));
    EXPECT_NE(std::string::npos, output.find("zero-argument-format"));
    EXPECT_EQ(std::string::npos, output.find("{ 7"));
#if M1104_HAS_STD_FORMAT
    EXPECT_THROW(mental1104::log.errorf("{", 7), std::format_error);
#endif
}

TEST(ContainerPrinterTest, HiddenInfoPreservesLayout) {
    const std::vector<int> values{1, 2};
    const std::forward_list<int> forward{1, 2};
    const std::unordered_map<std::string, int> entries{{"b", 2}, {"a", 1}};
    EXPECT_EQ(
        "{1, 2}\n", mental1104::log_detail::format_container(values, false));
    EXPECT_EQ(
        "{1, 2}\n", mental1104::log_detail::format_container(forward, false));
    EXPECT_EQ("{\n    \"a\": \"1\",\n    \"b\": \"2\"\n}\n",
        mental1104::log_detail::format_container(entries, false));
}

TEST(LogTest, FormattingPreservesBackendSemantics) {
    EXPECT_EQ("value=7", mental1104::detail::format_flexible("value=%d", 7));
    EXPECT_EQ("%", mental1104::detail::format_flexible("%%"));
    EXPECT_EQ(" ", mental1104::detail::format_printf(""));
    EXPECT_EQ("%s text",
        mental1104::detail::format_printf("%s", std::string("text")));
    EXPECT_EQ("", mental1104::detail::to_string());
    EXPECT_EQ("a1b2", mental1104::detail::to_string("a", 1, "b", 2));
#if M1104_HAS_STD_FORMAT
    EXPECT_EQ("value=7", mental1104::detail::format_flexible("value={}", 7));
    EXPECT_EQ(
        "value=7 %%", mental1104::detail::format_flexible("value={} %%", 7));
    EXPECT_EQ("plain", mental1104::detail::format_flexible("plain"));
    EXPECT_THROW(
        mental1104::detail::format_flexible("{", 7), std::format_error);
#else
    EXPECT_EQ("value={} 7", mental1104::detail::format_flexible("value={}", 7));
    EXPECT_EQ(
        "value={} %", mental1104::detail::format_flexible("value={} %%", 7));
    EXPECT_EQ("plain ", mental1104::detail::format_flexible("plain"));
    EXPECT_EQ("{ 7", mental1104::detail::format_flexible("{", 7));
#endif
}

namespace {
std::string expected_container_prefix(int line, int size) {
    std::string prefix;
#if M1104_LOG_HAS_SOURCE_LOCATION
    prefix = std::string("[File: ") + __FILE__ +
             ", Line: " + std::to_string(line) + "] ";
#else
    (void)line;
#endif
    if (size >= 0) prefix += "(size: " + std::to_string(size) + ") \n";
    return prefix;
}
}  // namespace

TEST(ContainerPrinterTest, PrintForwardList) {
    const std::forward_list<int> values{1, 2, 3, 4, 5, 6, 7};
    // clang-format off
    const int line = __LINE__; const auto out = mental1104::log_detail::format_container(values);
    // clang-format on
    EXPECT_EQ(
        expected_container_prefix(line, -1) + "{1, 2, 3, 4, 5, 6, 7}\n", out);
}

TEST(ContainerPrinterTest, PrintList) {
    const std::list<int> values{1, 2, 3, 4, 5, 6, 7};
    // clang-format off
    const int line = __LINE__; const auto out = mental1104::log_detail::format_container(values);
    // clang-format on
    EXPECT_EQ(
        expected_container_prefix(line, 7) + "{1, 2, 3, 4, 5, 6, 7}\n", out);
}

TEST(ContainerPrinterTest, PrintVector) {
    const std::vector<int> values{1, 2, 3, 4, 5, 6, 7};
    // clang-format off
    const int line = __LINE__; const auto out = mental1104::log_detail::format_container(values);
    // clang-format on
    EXPECT_EQ(
        expected_container_prefix(line, 7) + "{1, 2, 3, 4, 5, 6, 7}\n", out);
}

TEST(ContainerPrinterTest, PrintMap) {
    const std::map<std::string, int> values{{"a", 1}, {"b", 2}, {"c", 3}};
    // clang-format off
    const int line = __LINE__; const auto out = mental1104::log_detail::format_container(values);
    // clang-format on
    EXPECT_EQ(
        expected_container_prefix(line, 3) +
            "{\n    \"a\": \"1\",\n    \"b\": \"2\",\n    \"c\": \"3\"\n}\n",
        out);

    const std::map<std::string, std::unordered_map<std::string, int>> nested{
        {"outer1", {{"a", 1}, {"b", 2}}}, {"outer2", {{"c", 3}, {"d", 4}}}};
    // clang-format off
    const int nested_line = __LINE__; const auto nested_out = mental1104::log_detail::format_container(nested);
    // clang-format on
    EXPECT_EQ(expected_container_prefix(nested_line, 2) +
                  "{\n    \"outer1\": {\n        \"a\": \"1\",\n        \"b\": "
                  "\"2\"\n"
                  "    },\n    \"outer2\": {\n        \"c\": \"3\",\n        "
                  "\"d\": \"4\"\n    }\n}\n",
        nested_out);
}

TEST(ContainerPrinterTest, PrintUnorderMap) {
    const std::unordered_map<std::string, int> values{
        {"x", 10}, {"y", 20}, {"z", 30}};
    // clang-format off
    const int line = __LINE__; const auto out = mental1104::log_detail::format_container(values);
    // clang-format on
    EXPECT_EQ(
        expected_container_prefix(line, 3) +
            "{\n    \"x\": \"10\",\n    \"y\": \"20\",\n    \"z\": \"30\"\n}\n",
        out);

    const std::unordered_map<std::string, std::unordered_map<std::string, int>>
        nested{
            {"outer1", {{"a", 1}, {"b", 2}}}, {"outer2", {{"c", 3}, {"d", 4}}}};
    // clang-format off
    const int nested_line = __LINE__; const auto nested_out = mental1104::log_detail::format_container(nested);
    // clang-format on
    EXPECT_EQ(expected_container_prefix(nested_line, 2) +
                  "{\n    \"outer1\": {\n        \"a\": \"1\",\n        \"b\": "
                  "\"2\"\n"
                  "    },\n    \"outer2\": {\n        \"c\": \"3\",\n        "
                  "\"d\": \"4\"\n    }\n}\n",
        nested_out);
}

TEST(LRUFunctionCacheTest, PrintStatistics) {
    auto cache = make_lru_cache(3, [](int x) { return x * x; });
    cache(1);
    cache(1);
    EXPECT_EQ(mental1104::log_detail::format_value(cache),
        "{hits: 1, misses: 1, currsize: 1, maxsize: 3}");
}

TEST(LFUFunctionCacheTest, PrintStatistics) {
    auto cache = make_lfu_cache(3, [](int x) { return x * x; });
    cache(2);
    EXPECT_EQ(mental1104::log_detail::format_value(cache),
        "{hits: 0, misses: 1, currsize: 1, maxsize: 3}");
    auto unlimited = mental1104::make_cache([] { return 42; });
    EXPECT_EQ(mental1104::log_detail::format_value(unlimited),
        "{hits: 0, misses: 0, currsize: 0, maxsize: unbounded}");
}
