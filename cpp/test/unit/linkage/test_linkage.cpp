#include <gtest/gtest.h>

#include "linkage_consumer.h"
#include "mental1104/platform/c_api/c_api_raii.h"

TEST(CompiledLinkage, CallerTemplatesUseRuntimeCore) {
    const auto observed = linkage_test::observe_consumer();
    EXPECT_EQ("mixed", observed.normalized);
    EXPECT_EQ(42, observed.computed);
    EXPECT_TRUE(observed.membership);
    EXPECT_TRUE(observed.parse_ok);
    EXPECT_TRUE(observed.owns_file);
    EXPECT_TRUE(observed.has_random_key);
    EXPECT_EQ(10, observed.backoff_millis);
    EXPECT_TRUE(observed.uses_std_string_view);
#if M1104_EXPECTED_CXX_STANDARD >= 20
    EXPECT_EQ(2, observed.coroutine_steps);
#else
    EXPECT_EQ(0, observed.coroutine_steps);
#endif
}

TEST(CompiledLinkage, LogLevelIsSharedAcrossTranslationUnits) {
    const auto previous = mental1104::get_log_level();
    auto restore = mental1104::make_scope_exit(
        [previous] { mental1104::set_log_level(previous); });
    mental1104::set_log_level(mental1104::LogLevel::Error);
    EXPECT_EQ(mental1104::LogLevel::Error, linkage_test::consumer_log_level());
    testing::internal::CaptureStdout();
    linkage_test::write_consumer_log();
    EXPECT_TRUE(testing::internal::GetCapturedStdout().empty());
}
