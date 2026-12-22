#include "mental1104/core/string/string_utils.h"

#include <algorithm>
#include <cctype>

namespace mental1104 {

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
