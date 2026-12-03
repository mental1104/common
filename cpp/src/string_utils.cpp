#include "mental1104/string_utils.h"

#include <algorithm>
#include <cctype>

namespace mental1104 {

/// 按当前 C locale 逐字节转小写，转换前提升为 unsigned char
/// 以避免负值未定义行为。
/// @param text 只读输入，不保存视图，可含 NUL。
/// @return 与输入等长的独立小写字符串。
std::string to_lower(string_view text) {
    /// 转换一个字节，保留当前 C locale 不识别的字符。
    /// @param c 输入字节。
    /// @return 转换后的小写字节。
    const auto lower = [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    std::string out(text.size(), '\0');
    std::transform(text.begin(), text.end(), out.begin(), lower);
    return out;
}

/// 按当前 C locale 逐字节转大写，转换前提升为 unsigned char
/// 以避免负值未定义行为。
/// @param text 只读输入，不保存视图，可含 NUL。
/// @return 与输入等长的独立大写字符串。
std::string to_upper(string_view text) {
    /// 转换一个字节，保留当前 C locale 不识别的字符。
    /// @param c 输入字节。
    /// @return 转换后的大写字节。
    const auto upper = [](char c) {
        return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    };
    std::string out(text.size(), '\0');
    std::transform(text.begin(), text.end(), out.begin(), upper);
    return out;
}

}  // namespace mental1104
