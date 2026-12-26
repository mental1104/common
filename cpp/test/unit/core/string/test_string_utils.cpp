#include <gtest/gtest.h>

#include <string>

#include "mental1104/core/string/string_utils.h"

TEST(StringUtilsTest, ConvertsCaseWithoutChangingInput) {
    // 同一输入可用于不同转换；数字和标点原样保留。
    const std::string text = "Hello CPP! 123";
    const auto lower = mental1104::to_lower(text);
    const auto upper = mental1104::to_upper(text);
    EXPECT_EQ(lower, "hello cpp! 123");
    EXPECT_EQ(upper, "HELLO CPP! 123");
    EXPECT_EQ(text, "Hello CPP! 123");
}

TEST(StringUtilsTest, AcceptsEmptyInput) {
    EXPECT_EQ(mental1104::to_lower(mental1104::string_view{}), "");
    EXPECT_EQ(mental1104::to_upper(mental1104::string_view{}), "");
}

TEST(StringUtilsTest, PreservesEmbeddedNullAndLength) {
    const std::string text("Ab\0Cd", 5);
    EXPECT_EQ(mental1104::to_lower(text), std::string("ab\0cd", 5));
    EXPECT_EQ(mental1104::to_upper(text), std::string("AB\0CD", 5));
}

TEST(StringUtilsTest, ResultsOwnTheirStorage) {
    std::string text = "AbC";
    const auto lower = mental1104::to_lower(text);
    const auto upper = mental1104::to_upper(text);
    text.assign("changed");
    EXPECT_EQ(lower, "abc");
    EXPECT_EQ(upper, "ABC");
}

TEST(StringUtilsTest, RespectsViewBounds) {
    const std::string text = "xAbCy";
    const mental1104::string_view part(text.data() + 1, 3);
    EXPECT_EQ(mental1104::to_lower(part), "abc");
    EXPECT_EQ(mental1104::to_upper(part), "ABC");
}
