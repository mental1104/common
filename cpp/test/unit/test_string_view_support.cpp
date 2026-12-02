#include <gtest/gtest.h>

#include <type_traits>

#include "mental1104/meta/compat/string_view_support.h"

/// 最小完整用法：从存活的字符数组构造字符串兼容类型，并读取指定范围。
TEST(StringViewSupportTest, ReadCharacterRange) {
    // 显式长度保留中间的 NUL；字符数组在整个读取期间保持存活。
    const char text[] = {'a', '\0', 'b', 'c'};
    const mental1104::string_view value(text, 3);
    EXPECT_EQ(3U, value.size());
    EXPECT_EQ('a', value[0]);
    EXPECT_EQ('\0', value[1]);
    EXPECT_EQ('b', value[2]);
    // 无需手动释放：旧标准的副本由析构释放，新标准的视图不拥有字符数组。
}

/// 核对既有的类型与所有权契约，防止分离头文件时改变旧标准的复制行为。
TEST(StringViewSupportTest, PreserveOwnershipForLanguageStandard) {
    char text[] = "abc";
    const mental1104::string_view value(text, 3);
    text[0] = 'z';
#if M1104_HAS_CXX17
    static_assert(
        std::is_same<mental1104::string_view, std::string_view>::value,
        "C++17 and later must use std::string_view");
    EXPECT_EQ(1, M1104_HAS_STRING_VIEW);
    EXPECT_EQ(text, value.data());
    EXPECT_EQ('z', value[0]);
#else
    static_assert(std::is_same<mental1104::string_view, std::string>::value,
        "C++11 and C++14 must use std::string");
    EXPECT_EQ(0, M1104_HAS_STRING_VIEW);
    EXPECT_NE(text, value.data());
    EXPECT_EQ('a', value[0]);
#endif
}
