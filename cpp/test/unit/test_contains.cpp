#include <gtest/gtest.h>

#include <list>
#include <map>
#include <scoped_allocator>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "mental1104/contains.h"

namespace {

/// 为测试构造确定的 ASCII 大小写等价规则，不依赖进程 locale。
/// @param text 待规范化的独立副本。
/// @return 仅将 ASCII 大写字母转小写的字符串。
std::string fold_ascii(std::string text) {
    for (char &c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

/// 按 ASCII 不区分大小写的字典序比较键。
struct CaseInsensitiveLess {
    /// 比较规范化后的键，不修改输入。
    /// @param left 左侧只读键。
    /// @param right 右侧只读键。
    /// @return 左键排序在右键之前时为 true。
    bool operator()(const std::string &left, const std::string &right) const {
        return fold_ascii(left) < fold_ascii(right);
    }
};

/// 为不区分 ASCII 大小写的等价键产生相同哈希。
struct CaseInsensitiveHash {
    /// 对规范化后的键计算哈希。
    /// @param key 只读查询键。
    /// @return 规范化字符串的哈希值。
    std::size_t operator()(const std::string &key) const {
        return std::hash<std::string>{}(fold_ascii(key));
    }
};

/// 判断两个键在 ASCII 大小写归一后是否等价。
struct CaseInsensitiveEqual {
    /// 比较规范化后的键，不使用原始字符串相等规则。
    /// @param left 左侧只读键。
    /// @param right 右侧只读键。
    /// @return 忽略大小写后相等时为 true。
    bool operator()(const std::string &left, const std::string &right) const {
        return fold_ascii(left) == fold_ascii(right);
    }
};

/// 只探测公开 contains 表达式是否可用，不调用内部实现。
/// @tparam Container 待查询的容器类型。
/// @tparam Key 查询参数类型。
/// @param priority 优先匹配占位参数。
/// @return 公开调用合法时使用的编译期真值。
template <typename Container, typename Key>
auto can_query(int /*priority*/)
    -> decltype(mental1104::contains(std::declval<const Container &>(),
                    std::declval<const Key &>()),
        std::true_type{});

/// 公开调用不合法时保留编译期失败证据，不回退为运行时查询。
/// @tparam Container 待查询的容器类型。
/// @tparam Key 查询参数类型。
/// @param ... 低优先级匹配占位参数。
/// @return 编译期假值。
template <typename Container, typename Key>
std::false_type can_query(...);

}  // namespace

/// 准备容器后直接查询元素，并读取存在与不存在两种结果。
TEST(ContainsTest, VectorTest) {
    std::vector<int> vec = {1, 2, 3, 4, 5};
    EXPECT_TRUE(mental1104::contains(vec, 3));   // 测试元素 3 存在
    EXPECT_FALSE(mental1104::contains(vec, 6));  // 测试元素 6 不存在
}

/// 验证链表中的字符串按元素内容匹配。
TEST(ContainsTest, ListTest) {
    std::list<std::string> str_list = {"apple", "banana", "cherry"};
    EXPECT_TRUE(
        mental1104::contains(str_list, "banana"));  // 测试字符串 "banana" 存在
    EXPECT_FALSE(mental1104::contains(str_list,
        "orange"));  // 测试字符串 "orange" 不存在
}

/// 验证有序集合按键查询存在与不存在的元素。
TEST(ContainsTest, SetTest) {
    std::set<int> int_set = {10, 20, 30, 40};
    EXPECT_TRUE(mental1104::contains(int_set, 30));  // 测试元素 30 存在
    EXPECT_FALSE(mental1104::contains(int_set, 50));  // 测试元素 50 不存在
}

/// 验证映射查询的是键，而不是映射值。
TEST(ContainsTest, MapTest) {
    std::map<int, std::string> num_map = {{1, "one"}, {2, "two"}, {3, "three"}};
    EXPECT_TRUE(mental1104::contains(num_map, 2));   // 测试键 2 存在
    EXPECT_FALSE(mental1104::contains(num_map, 4));  // 测试键 4 不存在
}

/// 验证空容器没有任何匹配元素。
TEST(ContainsTest, EmptyContainerTest) {
    std::vector<int> empty_vec;
    EXPECT_FALSE(mental1104::contains(empty_vec, 1));  // 测试空容器，元素不存在
}

/// 验证哈希映射使用键查找，值相同不意味着键存在。
TEST(ContainsTest, UnorderedMapTest) {
    const std::unordered_map<int, int> values = {{1, 99}};
    EXPECT_TRUE(mental1104::contains(values, 1));
    EXPECT_FALSE(mental1104::contains(values, 99));
}

/// 有序映射及其 multi 版本必须沿用比较器的键等价规则。
TEST(ContainsTest, OrderedMapsRespectCustomComparator) {
    const std::map<std::string, int, CaseInsensitiveLess> values = {
        {"Hello", 7}};
    const std::multimap<std::string, int, CaseInsensitiveLess> repeated = {
        {"Hello", 7}, {"HELLO", 9}};
    EXPECT_TRUE(mental1104::contains(values, "hello"));
    EXPECT_FALSE(mental1104::contains(values, "missing"));
    EXPECT_EQ(repeated.size(), 2u);
    EXPECT_TRUE(mental1104::contains(repeated, "hello"));
    EXPECT_FALSE(mental1104::contains(repeated, "missing"));
}

/// 集合及其 multi 版本必须使用比较器等价，而不是字符串 operator==。
TEST(ContainsTest, OrderedSetsRespectCustomComparator) {
    const std::set<std::string, CaseInsensitiveLess> values = {"Hello"};
    const std::multiset<std::string, CaseInsensitiveLess> repeated = {
        "Hello", "HELLO"};
    EXPECT_TRUE(mental1104::contains(values, "hello"));
    EXPECT_FALSE(mental1104::contains(values, "missing"));
    EXPECT_EQ(repeated.size(), 2u);
    EXPECT_TRUE(mental1104::contains(repeated, "hello"));
    EXPECT_FALSE(mental1104::contains(repeated, "missing"));
}

/// 无序映射及其 multi 版本必须使用配套的自定义哈希和键相等规则。
TEST(ContainsTest, UnorderedMapsRespectCustomHashAndEquality) {
    const std::unordered_map<std::string, int, CaseInsensitiveHash,
        CaseInsensitiveEqual>
        values = {{"Hello", 7}};
    const std::unordered_multimap<std::string, int, CaseInsensitiveHash,
        CaseInsensitiveEqual>
        repeated = {{"Hello", 7}, {"HELLO", 9}};
    EXPECT_TRUE(mental1104::contains(values, "hello"));
    EXPECT_FALSE(mental1104::contains(values, "missing"));
    EXPECT_EQ(repeated.size(), 2u);
    EXPECT_TRUE(mental1104::contains(repeated, "hello"));
    EXPECT_FALSE(mental1104::contains(repeated, "missing"));
}

/// 无序集合及其 multi 版本必须沿用键相等规则，不按元素相等扫描。
TEST(ContainsTest, UnorderedSetsRespectCustomHashAndEquality) {
    const std::unordered_set<std::string, CaseInsensitiveHash,
        CaseInsensitiveEqual>
        values = {"Hello"};
    const std::unordered_multiset<std::string, CaseInsensitiveHash,
        CaseInsensitiveEqual>
        repeated = {"Hello", "HELLO"};
    EXPECT_TRUE(mental1104::contains(values, "hello"));
    EXPECT_FALSE(mental1104::contains(values, "missing"));
    EXPECT_EQ(repeated.size(), 2u);
    EXPECT_TRUE(mental1104::contains(repeated, "hello"));
    EXPECT_FALSE(mental1104::contains(repeated, "missing"));
}

/// 分配器不应影响有序和无序映射的重载选择，也不能把映射值当作键。
TEST(ContainsTest, MapsAcceptNonDefaultAllocator) {
    using Entry = std::pair<const int, int>;
    using Allocator = std::scoped_allocator_adaptor<std::allocator<Entry>>;
    const std::map<int, int, std::less<int>, Allocator> ordered = {{1, 99}};
    const std::unordered_map<int, int, std::hash<int>, std::equal_to<int>,
        Allocator>
        hashed = {{1, 99}};
    EXPECT_TRUE(mental1104::contains(ordered, 1));
    EXPECT_FALSE(mental1104::contains(ordered, 99));
    EXPECT_TRUE(mental1104::contains(hashed, 1));
    EXPECT_FALSE(mental1104::contains(hashed, 99));
}

/// 空关联容器在两种查找后端中均报告不存在。
TEST(ContainsTest, EmptyAssociativeContainersReturnFalse) {
    EXPECT_FALSE(mental1104::contains(std::map<int, int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::multimap<int, int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::unordered_map<int, int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::unordered_multimap<int, int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::set<int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::multiset<int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::unordered_set<int>{}, 1));
    EXPECT_FALSE(mental1104::contains(std::unordered_multiset<int>{}, 1));
}

/// 字符串 find 返回位置而非迭代器，contains 仍按单个字符扫描。
TEST(ContainsTest, StringCharacterLookupUsesElementSemantics) {
    const std::string text("Ab\0C", 4);
    EXPECT_TRUE(mental1104::contains(text, 'b'));
    EXPECT_TRUE(mental1104::contains(text, '\0'));
    EXPECT_FALSE(mental1104::contains(text, 'x'));
}

/// 键值对虽然是 map 的元素，但不能成为隐式元素扫描的查询参数。
TEST(ContainsTest, RejectsInvalidAssociativeQueriesAtCompileTime) {
    using Map = std::map<int, int>;
    using MultiMap = std::multimap<int, int>;
    using HashMap = std::unordered_map<int, int>;
    using MultiHashMap = std::unordered_multimap<int, int>;
    static_assert(decltype(can_query<Map, int>(0))::value,
        "valid map key must be accepted");
    static_assert(!decltype(can_query<Map, Map::value_type>(0))::value,
        "map entry must not fall back to element scan");
    static_assert(
        !decltype(can_query<MultiMap, MultiMap::value_type>(0))::value,
        "multimap entry must not fall back to element scan");
    static_assert(!decltype(can_query<HashMap, HashMap::value_type>(0))::value,
        "unordered map entry must not fall back to element scan");
    static_assert(
        !decltype(can_query<MultiHashMap, MultiHashMap::value_type>(0))::value,
        "unordered multimap entry must not fall back to element scan");
    SUCCEED();  // 编译期断言承担本用例的契约验证。
}
