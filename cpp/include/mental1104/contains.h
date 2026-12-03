#ifndef MENTAL1104_CONTAINS_H
#define MENTAL1104_CONTAINS_H

#include <algorithm>
#include <map>
#include <type_traits>
#include <unordered_map>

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

/// 无可用成员查找且无 key_type 时，按元素相等进行线性扫描。
/// @param c 只读容器，提供 begin/end，不保存引用。
/// @param value 待比较的元素，须可与容器元素进行相等比较。
/// @param priority 长整型优先级占位；仅在成员 find 重载不可用时被选中。
/// @return 至少一个元素相等时为 true，否则为 false。
template <typename Container, typename T>
typename std::enable_if<!ContainsHasKeyType<Container>::value, bool>::type
contains_impl(const Container &c, const T &value, long /*priority*/) {
    return std::find(c.begin(), c.end(), value) != c.end();
}

}  // namespace detail

/// 判断键或元素是否存在；优先采用迭代器式成员 find，否则线性扫描元素。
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
