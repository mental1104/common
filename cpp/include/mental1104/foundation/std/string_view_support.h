#ifndef MENTAL1104_STD_STRING_VIEW_SUPPORT_H
#define MENTAL1104_STD_STRING_VIEW_SUPPORT_H

/// @file
/// 字符串兼容类型；与只负责版本探测和构建配置的 compiler_support.h 分离。
#include <string_view>

#include "mental1104/foundation/std/environment/compiler_support.h"
#define M1104_HAS_STRING_VIEW 1

namespace mental1104 {
/// 视图借用字符存储，不延长其生命周期。
using string_view = std::string_view;
}  // namespace mental1104

#endif  // MENTAL1104_STD_STRING_VIEW_SUPPORT_H
