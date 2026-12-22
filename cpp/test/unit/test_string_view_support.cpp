#include <gtest/gtest.h>

#include <type_traits>

#include "mental1104/std/compat/string_view_support.h"

/// 最小完整用法：从存活的字符数组构造字符串兼容类型，并读取指定范围。
TEST(StringViewSupportTest, ReadCharacterRange) {
    // 显式长度保留中间的 NUL；字符数组在整个读取期间保持存活。
    const char text[] = {'a', '\0', 'b', 'c'};
    const mental1104::string_view value(text, 3);
    EXPECT_EQ(3U, value.size());
    EXPECT_EQ('a', value[0]);
    EXPECT_EQ('\0', value[1]);
    EXPECT_EQ('b', value[2]);
    // 无需手动释放：视图不拥有字符数组。
}

/// 视图应直接反映底层字符的变化。
TEST(StringViewSupportTest, BorrowCharacterStorage) {
    char text[] = "abc";
    const mental1104::string_view value(text, 3);
    text[0] = 'z';
    static_assert(
        std::is_same<mental1104::string_view, std::string_view>::value,
        "C++17 and later must use std::string_view");
    EXPECT_EQ(1, M1104_HAS_STRING_VIEW);
    EXPECT_EQ(text, value.data());
    EXPECT_EQ('z', value[0]);
}
