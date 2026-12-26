#include <string>

#include "mental1104/core/string/string_utils.h"

int main() {
    // 按库的实际标准编译：准备输入、调用公开 API、验证结果及独立所有权。
    const std::string text = "Hello CPP! 123";
    auto lower = mental1104::to_lower(text);
    const auto upper = mental1104::to_upper(text);
    if (lower != "hello cpp! 123" || upper != "HELLO CPP! 123" ||
        text != "Hello CPP! 123")
        return 1;
    lower[0] = 'x';
    if (text[0] != 'H' ||
        !mental1104::to_lower(mental1104::string_view{}).empty())
        return 2;
    const std::string binary("Ab\0Cd", 5);
    return mental1104::to_lower(binary) == std::string("ab\0cd", 5) &&
                   mental1104::to_upper(binary) == std::string("AB\0CD", 5)
               ? 0
               : 3;
}
