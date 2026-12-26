#ifndef MENTAL1104_LOGGING_DETAIL_CONTAINER_PRINTER_H
#define MENTAL1104_LOGGING_DETAIL_CONTAINER_PRINTER_H

/// @file
/// 日志内部的容器打印实现；模板保留调用方类型，版本差异只影响必要的适配点。
#include <algorithm>
#include <forward_list>
#include <iterator>
#include <list>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "mental1104/foundation/std/environment/compiler_support.h"

#if M1104_HAS_CXX20 && M1104_HAS_INCLUDE(<source_location>)
#include <source_location>
#endif
#if defined(__cpp_lib_source_location) && __cpp_lib_source_location >= 201907L
#define M1104_LOG_HAS_SOURCE_LOCATION 1
#else
#define M1104_LOG_HAS_SOURCE_LOCATION 0
/// 不支持 source_location 时保留既有参数类型，不伪造调用位置。
struct no_source_location {};
#endif

namespace mental1104 {
namespace log_detail {

// 默认实参必须留在调用方可见的声明中，不能通过普通包装函数取得调用位置。
#if M1104_LOG_HAS_SOURCE_LOCATION
using source_location_type = std::source_location;
template <typename Container>
std::string format_container(const Container &c, bool show_info = true,
    source_location_type loc = std::source_location::current());

template <typename SourceLocation>
void print_source_location(SourceLocation loc, std::ostream &out) {
    out << "[File: " << loc.file_name() << ", Line: " << loc.line() << "] ";
}
#else
using source_location_type = no_source_location;
template <typename Container>
std::string format_container(const Container &c, bool show_info = true,
    source_location_type loc = no_source_location());

template <typename SourceLocation>
void print_source_location(SourceLocation /*loc*/, std::ostream & /*out*/) {}
#endif

template <typename T, typename = void>
struct has_size_method : std::false_type {};
/// size() 表达式有效时启用大小读取。
template <typename T>
struct has_size_method<T,
    std::void_t<decltype(std::declval<const T &>().size())>>
    : std::true_type {};

/// 标记日志已支持的序列类型，其他类型仍沿用普通流式输出。
template <typename T>
struct is_sequence : std::false_type {};
template <typename T>
struct is_sequence<std::vector<T>> : std::true_type {};
template <typename T>
struct is_sequence<std::list<T>> : std::true_type {};
template <typename T>
struct is_sequence<std::forward_list<T>> : std::true_type {};

/// 标记使用键值布局打印的 map 类型。
template <typename T>
struct is_map_like : std::false_type {};
template <typename K, typename V>
struct is_map_like<std::map<K, V>> : std::true_type {};
template <typename K, typename V>
struct is_map_like<std::unordered_map<K, V>> : std::true_type {};

template <typename Container, typename SourceLocation>
void maybe_print_info(
    const Container &c, bool show_info, std::ostream &out, SourceLocation loc) {
    if (!show_info) return;
    print_source_location(loc, out);
    if constexpr (has_size_method<Container>::value) {
        out << "(size: " << c.size() << ") " << std::endl;
    }
}

template <typename Container, typename SourceLocation>
void format_sequence(
    const Container &c, bool show_info, std::ostream &out, SourceLocation loc) {
    maybe_print_info(c, show_info, out, loc);
    out << "{";
    bool first = true;
    for (const auto &element : c) {
        if (!first) out << ", ";
        out << element;
        first = false;
    }
    out << "}" << std::endl;
}

template <typename Map>
std::vector<
    std::pair<typename Map::key_type, const typename Map::mapped_type *>>
sorted_map_items(const Map &m) {
    using Item =
        std::pair<typename Map::key_type, const typename Map::mapped_type *>;
    std::vector<Item> items;
    items.reserve(m.size());
    for (const auto &kv : m) items.emplace_back(kv.first, &kv.second);
    // 按键排序，值通过指针借用，不复制。
    std::sort(items.begin(), items.end(),
        [](const Item &a, const Item &b) { return a.first < b.first; });
    return items;
}

template <typename K, typename V, typename SourceLocation>
void format_map_entry(const K &key, const V &value, bool is_first_element,
    int indent_level, std::ostream &out, SourceLocation loc,
    int indent_width = 4);

template <typename Map, typename SourceLocation>
void write_map_entries(const Map &m, int indent_level, std::ostream &out,
    SourceLocation loc, int indent_width) {
    bool first = true;
    for (const auto &kv : sorted_map_items(m)) {
        format_map_entry(
            kv.first, *kv.second, first, indent_level, out, loc, indent_width);
        first = false;
    }
}

template <typename V, typename SourceLocation>
void format_map_value(const V &value, int indent_level, std::ostream &out,
    SourceLocation loc, int indent_width, std::true_type /*map_tag*/) {
    out << "{\n";
    write_map_entries(
        value, indent_level + 1, out, loc, indent_width);
    out << "\n" << std::string(indent_level * indent_width, ' ') << "}";
}

template <typename V, typename SourceLocation>
void format_map_value(const V &value, int /*indent_level*/, std::ostream &out,
    SourceLocation /*loc*/, int /*indent_width*/, std::false_type /*map_tag*/) {
    out << "\"" << value << "\"";
}

template <typename K, typename V, typename SourceLocation>
void format_map_entry(const K &key, const V &value, bool is_first_element,
    int indent_level, std::ostream &out, SourceLocation loc, int indent_width) {
    if (!is_first_element) out << ",\n";
    out << std::string(indent_level * indent_width, ' ') << "\"" << key
        << "\": ";
    format_map_value(value, indent_level, out, loc, indent_width,
        typename is_map_like<V>::type{});
}

template <typename K, typename V, typename SourceLocation>
void format_map_like(const std::map<K, V> &m, bool show_info, std::ostream &out,
    SourceLocation loc, int indent_width = 4) {
    maybe_print_info(m, show_info, out, loc);
    out << "{\n";
    write_map_entries(m, 1, out, loc, indent_width);
    out << "\n}" << std::endl;
}

template <typename K, typename V, typename SourceLocation>
void format_map_like(const std::unordered_map<K, V> &m, bool show_info,
    std::ostream &out, SourceLocation loc, int indent_width = 4) {
    maybe_print_info(m, show_info, out, loc);
    out << "{\n";
    write_map_entries(m, 1, out, loc, indent_width);
    out << "\n}" << std::endl;
}

template <typename Container, typename SourceLocation>
void format_container_select(const Container &c, bool show_info,
    std::ostream &out, SourceLocation loc, std::true_type /*map_tag*/) {
    format_map_like(c, show_info, out, loc);
}

template <typename Container, typename SourceLocation>
void format_container_select(const Container &c, bool show_info,
    std::ostream &out, SourceLocation loc, std::false_type /*map_tag*/) {
    format_sequence(c, show_info, out, loc);
}

template <typename Container>
std::string format_container(
    const Container &c, bool show_info, source_location_type loc) {
    std::ostringstream out;
    format_container_select(
        c, show_info, out, loc, typename is_map_like<Container>::type{});
    return out.str();
}

/// 标记参与结构化日志格式化的类型；现有适配器可继续显式特化。
template <typename T>
struct is_supported : std::false_type {};
template <typename T>
struct is_supported<std::vector<T>> : std::true_type {};
template <typename T>
struct is_supported<std::list<T>> : std::true_type {};
template <typename T>
struct is_supported<std::forward_list<T>> : std::true_type {};
template <typename K, typename V>
struct is_supported<std::map<K, V>> : std::true_type {};
template <typename K, typename V>
struct is_supported<std::unordered_map<K, V>> : std::true_type {};

template <typename T>
typename std::enable_if<is_sequence<T>::value || is_map_like<T>::value,
    std::string>::type
format_supported(const T &val) {
    return format_container(val);
}

template <typename T>
typename std::enable_if<!is_sequence<T>::value && !is_map_like<T>::value,
    std::string>::type
format_supported(const T &val) {
    std::ostringstream out;
    out << val;
    return out.str();
}

template <typename T>
typename std::enable_if<is_supported<typename std::decay<T>::type>::value,
    std::string>::type
format_value(const T &val) {
    return format_supported(val);
}

template <typename T>
typename std::enable_if<!is_supported<typename std::decay<T>::type>::value,
    std::string>::type
format_value(const T &val) {
    std::ostringstream out;
    out << val;
    return out.str();
}

}  // namespace log_detail
}  // namespace mental1104

#endif  // MENTAL1104_LOGGING_DETAIL_CONTAINER_PRINTER_H
