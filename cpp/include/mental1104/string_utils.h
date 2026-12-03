#ifndef MENTAL1104_STRING_UTILS_H
#define MENTAL1104_STRING_UTILS_H

#include <string>

#include "mental1104/meta/compat/string_view_support.h"

namespace mental1104 {

/// 按当前 C locale 逐字节转为小写，不修改输入；不提供 Unicode 大小写转换。
/// @param text 只读文本，可含 NUL；不保存视图，长度由 text.size() 决定。
/// @return 独立的小写字符串，长度与输入相同；空输入返回空串。
std::string to_lower(string_view text);

/// 按当前 C locale 逐字节转为大写，不修改输入；不提供 Unicode 大小写转换。
/// @param text 只读文本，可含 NUL；不保存视图，长度由 text.size() 决定。
/// @return 独立的大写字符串，长度与输入相同；空输入返回空串。
std::string to_upper(string_view text);

}  // namespace mental1104

#endif
