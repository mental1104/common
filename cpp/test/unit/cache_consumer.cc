#include <string>

#include "mental1104/core/cache.h"
#include "mental1104/logging/adapters/cache_printer.h"

namespace {
struct MoveOnly {
    std::unique_ptr<int> value;
    MoveOnly() : value(new int(42)) {}
    MoveOnly(MoveOnly&&) = default;
    MoveOnly(const MoveOnly&) = delete;
    int operator()(const std::string& s) {
        return *value + static_cast<int>(s.size());
    }
};
}  // namespace

// 独立消费程序不链接 GoogleTest，实际按库标准编译；也可直接用 -std=c++11
// -fno-elide-constructors 编译，验证工厂返回对象不依赖强制复制消除。
int main() {
    auto lru = mental1104::make_lru_cache(MoveOnly());
    if (lru(std::string("a")) != 43 || lru(std::string("a")) != 43 ||
        lru.cache_info().hits != 1 || lru.cache_info().maxsize != 128)
        return 1;
    auto moved = std::move(lru);
    if (moved("a") != 43 || !moved.cache_erase("a")) return 2;
    auto lfu = mental1104::make_lfu_cache(0, [](int x) { return x + 1; });
    if (lfu(41) != 42 || lfu.cache_info().currsize) return 3;
    auto unlimited = mental1104::make_cache([] { return 42; });
    if (unlimited() != 42 || unlimited() != 42 ||
        !unlimited.cache_info().unbounded)
        return 4;
    if (mental1104::log_detail::format_value(unlimited) !=
        "{hits: 1, misses: 1, currsize: 1, maxsize: unbounded}")
        return 5;
    if (mental1104::detail::to_string(unlimited) !=
        "{hits: 1, misses: 1, currsize: 1, maxsize: unbounded}")
        return 7;
    auto identity = mental1104::make_lru_cache(2, [](int x) { return x; });
    if (identity(42) != 42) return 6;
    auto by_size =
        mental1104::make_lfu_cache([](const std::string& text) { return text; },
            [](const std::string& text) { return text.size(); });
    if (by_size("abc") != "abc" || by_size("xyz") != "abc" ||
        by_size.cache_info().maxsize != 128)
        return 8;
    auto by_text = mental1104::make_cache(
        [](int n) { return n; }, [](int n) { return std::to_string(n % 10); });
    if (by_text(1) != 1 || by_text(11) != 1) return 9;
    int (*empty)(int) = NULL;
    try {
        auto invalid = mental1104::make_cache(empty);
        (void)invalid;
        return 10;
    } catch (const std::invalid_argument&) {
    }
    return 0;
}
