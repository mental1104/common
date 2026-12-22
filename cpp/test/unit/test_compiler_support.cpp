#include <gtest/gtest.h>

#include <type_traits>

#include "mental1104/std/environment/compiler_support.h"

/// 最小完整用法：用版本宏选择编译分支，再在普通表达式中读取同一标记。
TEST(CompilerSupportTest, SelectLanguageBranch) {
    // 条件编译结果必须与普通表达式一致；此过程无需运行时资源。
#if M1104_HAS_CXX20
    const int selected = 1;
#else
    const int selected = 0;
#endif
    EXPECT_EQ(1, M1104_HAS_CXX17);
    EXPECT_EQ(selected, M1104_HAS_CXX20);
}

/// 公开标记保持 int 类型的 0/1，并可安全嵌入调用方的算术表达式。
TEST(CompilerSupportTest, PreserveIntegerTypeAndOperatorPrecedence) {
    static_assert(std::is_same<decltype(M1104_HAS_CXX11), int>::value &&
                      std::is_same<decltype(M1104_HAS_CXX14), int>::value &&
                      std::is_same<decltype(M1104_HAS_CXX17), int>::value &&
                      std::is_same<decltype(M1104_HAS_CXX20), int>::value &&
                      std::is_same<decltype(M1104_HAS_CXX23), int>::value &&
                      std::is_same<decltype(M1104_HAS_CXX26), int>::value,
        "language flags must preserve their int type");
    const int flags[] = {M1104_HAS_CXX11, M1104_HAS_CXX14, M1104_HAS_CXX17,
        M1104_HAS_CXX20, M1104_HAS_CXX23, M1104_HAS_CXX26};
    for (const int flag : flags) {
        EXPECT_TRUE(flag == 0 || flag == 1);
    }
    // 在宏外执行乘法和加法，覆盖缺少整体括号会改变含义的情况。
    EXPECT_EQ(2 * flags[0] + 3, 2 * M1104_HAS_CXX11 + 3);
    EXPECT_EQ(2 * flags[1] + 3, 2 * M1104_HAS_CXX14 + 3);
    EXPECT_EQ(2 * flags[2] + 3, 2 * M1104_HAS_CXX17 + 3);
    EXPECT_EQ(2 * flags[3] + 3, 2 * M1104_HAS_CXX20 + 3);
    EXPECT_EQ(2 * flags[4] + 3, 2 * M1104_HAS_CXX23 + 3);
    EXPECT_EQ(2 * flags[5] + 3, 2 * M1104_HAS_CXX26 + 3);
}
