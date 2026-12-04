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

/// 将合法类型列表映射为 void，兼容 C++11 的替换失败探测。
/// @tparam Types 仅用于检查是否合法的类型，不创建对象。
template <typename... Types>
struct ContainsVoid {
    using type = void;
};

/// 默认将没有 key_type 的容器视为允许元素扫描的容器。
/// @tparam Container 待检查的容器类型。
/// @tparam Enable 用于 key_type 的替换失败探测。
template <typename Container, typename Enable = void>
struct ContainsHasKeyType : std::false_type {};

/// 含 key_type 的容器必须使用键查找，不能因查询类型错误退回元素扫描。
/// @tparam Container 定义了 key_type 的容器类型。
template <typename Container>
struct ContainsHasKeyType<Container,
    typename ContainsVoid<typename Container::key_type>::type>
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
    typename ContainsVoid<
        typename std::iterator_traits<Iterator>::iterator_category,
        decltype(*std::declval<Iterator &>() ==
                 std::declval<const T &>())>::type>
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

/// 对标准输入迭代器使用标准算法，不额外执行一遍扫描。
/// @param first 已初始化的起点；标准算法复制后遍历。
/// @param last 已初始化的同类型终点，不保存引用。
/// @param value 只读查询值。
/// @param backend 标准算法分派标记。
/// @return 标准算法找到元素时为 true。
template <typename Iterator, typename T>
bool contains_scan(Iterator &first, Iterator &last, const T &value,
    std::true_type /*backend*/) {
    auto found = std::find(first, last, value);
    return found != last ? true : false;
}

/// 缺少标准迭代器契约时，仅按已探测的操作遍历。
/// 支持异构终点，以及只能在条件语境中转换为 bool 的相等结果。
/// @param first 起点；遍历会递增此局部迭代器，不修改容器元素。
/// @param last 终点，不保存引用。
/// @param value 只读查询值。
/// @param backend 基本遍历分派标记。
/// @return 找到相等元素时为 true，否则为 false。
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

/// 优先使用可与 end 比较的成员 find，保留容器自身的键等价和复杂度。
/// @param c 只读容器，不保存引用。
/// @param value 查询的键，必须支持成员 find。
/// @param priority 整型优先级占位；使此重载优先于扫描重载。
/// @return 成员查找结果不是 end 时为 true。
template <typename Container, typename T>
auto contains_impl(const Container &c, const T &value,
    int /*priority*/) -> decltype(c.find(value) != c.end()) {
    return c.find(value) != c.end();
}

/// 无成员查找且无 key_type 时扫描；优先 std::find，其次基本遍历。
/// 签名检查 const begin/end、局部值初始化、递增和条件表达式；
/// 不要求比较结果恰为 bool，也不要求元素必须是普通引用。
/// @tparam Container 提供只读 begin/end 的容器类型。
/// @tparam T 查询值类型。
/// @tparam Iterator 局部起点类型，按 auto 的规则去掉引用与 cv。
/// @tparam Sentinel 局部终点类型，可以不同于起点类型。
/// @param c 只读容器，begin/end 在扫描前各读取一次，不保存引用。
/// @param value 待比较的元素，须可与容器元素进行相等比较。
/// @param priority 长整型优先级占位；仅在成员 find 重载不可用时被选中。
/// @return 至少一个元素相等时为 true，否则为 false。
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

/// 判断键或元素是否存在；依次选择成员 find、std::find、基本元素遍历。
/// 含 key_type 的容器只允许键查找，非法查询不会回退为元素扫描。
/// @param c 只读容器，不保存引用；成员 find 须返回可与 end 比较的结果。
/// @param value 关联容器的查询键，或其他容器中按相等比较查找的元素。
/// @return 找到时为 true，空容器或未找到时为 false。
template <typename Container, typename T>
auto contains(const Container &c,
const T &value) -> decltype(detail::contains_impl(c, value, 0)) {
    return detail::contains_impl(c, value, 0);
}

}  // namespace mental1104

#endif
