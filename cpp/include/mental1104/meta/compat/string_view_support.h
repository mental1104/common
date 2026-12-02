#ifndef MENTAL1104_META_STRING_VIEW_SUPPORT_H
#define MENTAL1104_META_STRING_VIEW_SUPPORT_H

/// @file
/// 字符串兼容类型；与只负责版本探测和构建配置的 compiler_support.h 分离。
#include "mental1104/meta/environment/compiler_support.h"

#if M1104_HAS_CXX17
#include <string_view>
#define M1104_HAS_STRING_VIEW 1
#else
#include <string>
#define M1104_HAS_STRING_VIEW 0
#endif

namespace mental1104 {
/// C++17 起借用字符存储，不延长其生命周期；C++11/14 使用拥有数据的
/// std::string，构造时可能分配内存。此别名不提供跨标准的 ABI 兼容性。
#if M1104_HAS_STRING_VIEW
using string_view = std::string_view;
#else
using string_view = std::string;
#endif
}  // namespace mental1104

#endif  // MENTAL1104_META_STRING_VIEW_SUPPORT_H
