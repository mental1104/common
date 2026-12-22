#ifndef MENTAL1104_CONTAINS_H
#define MENTAL1104_CONTAINS_H

#include <algorithm>
#include <iterator>
#include <map>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace mental1104 {

namespace detail {

/// 默认将没有 key_type 的容器视为允许元素扫描的容器。
/// @tparam Container 待检查的容器类型。
/// @tparam Enable 用于 key_type 的替换失败探测。
template <typename Container, typename Enable = void>
struct ContainsHasKeyType : std::false_type {};

/// 含 key_type 的容器必须使用键查找，不能因查询类型错误退回元素扫描。
/// @tparam Container 定义了 key_type 的容器类型。
template <typename Container>
struct ContainsHasKeyType<Container,
    std::void_t<typename Container::key_type>>
    : std::true_type {};

/// 默认不将未知迭代器交给标准算法；基本遍历由扫描重载单独检查。
/// @tparam Iterator begin 返回值去掉引用和 cv 后的类型。
/// @tparam Sentinel end 返回值去掉引用和 cv 后的类型。
/// @tparam T 查询值类型。
/// @tparam Enable 用于 iterator_traits 的替换失败探测。
template <typename Iterator, typename Sentinel, typename T,
    typename Enable = void>
struct ContainsUseStdFind : std::false_type {};

/// 同类型、可复制的输入迭代器优先交给 std::find，保留标准库优化。
/// 迭代器须兑现其声明类别的契约；此处无法检查用户函数的函数体。
/// @tparam Iterator 声明了标准迭代器类别的迭代器类型。
/// @tparam Sentinel 范围终点类型；异构终点改用基本遍历。
/// @tparam T 查询值类型；相等结果须满足标准算法的隐式布尔转换。
template <typename Iterator, typename Sentinel, typename T>
struct ContainsUseStdFind<Iterator, Sentinel, T,
    std::void_t<
        typename std::iterator_traits<Iterator>::iterator_category,
        decltype(*std::declval<Iterator &>() ==
                 std::declval<const T &>())>>
    : std::integral_constant<bool,
          std::is_same<Iterator, Sentinel>::value &&
              std::is_copy_constructible<Iterator>::value &&
              std::is_convertible<const Iterator &, Iterator>::value &&
              std::is_convertible<decltype(*std::declval<Iterator &>() ==
                                           std::declval<const T &>()),
                  bool>::value &&
              std::is_convertible<
                  typename std::iterator_traits<Iterator>::iterator_category,
                  std::input_iterator_tag>::value> {};

template <typename Iterator, typename T>
bool contains_scan(Iterator &first, Iterator &last, const T &value,
    std::true_type /*backend*/) {
    auto found = std::find(first, last, value);
    return found != last ? true : false;
}

template <typename Iterator, typename Sentinel, typename T>
bool contains_scan(Iterator &first, Sentinel &last, const T &value,
    std::false_type /*backend*/) {
    for (; first != last; ++first) {
        if (*first == value) {
            return true;
        }
    }
    return false;
}

template <typename Container, typename T>
auto contains_impl(const Container &c, const T &value,
    int /*priority*/) -> decltype(c.find(value) != c.end()) {
    return c.find(value) != c.end();
}

template <typename Container, typename T,
    typename Iterator = typename std::decay<
        decltype(std::declval<const Container &>().begin())>::type,
    typename Sentinel = typename std::decay<
        decltype(std::declval<const Container &>().end())>::type>
auto contains_impl(const Container &c, const T &value, long /*priority*/) ->
    typename std::enable_if<
        !ContainsHasKeyType<Container>::value &&
            std::is_convertible<decltype(c.begin()), Iterator>::value &&
            std::is_convertible<decltype(c.end()), Sentinel>::value,
        decltype((void)++std::declval<Iterator &>(),
            (void)((std::declval<Iterator &>() != std::declval<Sentinel &>())
                       ? 0
                       : 0),
            (void)((*std::declval<Iterator &>() == value) ? 0 : 0),
            bool())>::type {
    auto first = c.begin();
    auto last = c.end();
    return contains_scan(
        first, last, value, ContainsUseStdFind<Iterator, Sentinel, T>{});
}

}  // namespace detail

template <typename Container, typename T>
auto contains(const Container &c,
const T &value) -> decltype(detail::contains_impl(c, value, 0)) {
    return detail::contains_impl(c, value, 0);
}

}  // namespace mental1104

#endif
