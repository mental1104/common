#include <gtest/gtest.h>

#include <forward_list>
#include <list>
#include <map>
#include <scoped_allocator>
#include <set>
#include <stack>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "mental1104/foundation/std/contains.h"
#include "mental1104/foundation/std/environment/compiler_support.h"

namespace {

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
    bool operator()(const std::string &left, const std::string &right) const {
        return fold_ascii(left) < fold_ascii(right);
    }
};

/// 为不区分 ASCII 大小写的等价键产生相同哈希。
struct CaseInsensitiveHash {
    std::size_t operator()(const std::string &key) const {
        return std::hash<std::string>{}(fold_ascii(key));
    }
};

/// 判断两个键在 ASCII 大小写归一后是否等价。
struct CaseInsensitiveEqual {
    bool operator()(const std::string &left, const std::string &right) const {
        return fold_ascii(left) == fold_ascii(right);
    }
};

template <typename Container, typename Key>
auto can_query(int /*priority*/)
    -> decltype(mental1104::contains(std::declval<const Container &>(),
                    std::declval<const Key &>()),
        std::true_type{});

template <typename Container, typename Key>
std::false_type can_query(...);

/// 没有相等运算的元素，用来验证探测不会误报可查询。
struct NonComparable {};

/// 只允许条件语境转换，防止探测无意要求比较结果恰为 bool。
struct ConditionResult {
    bool value;

    explicit operator bool() const { return value; }
};

/// 支持相等比较，但比较结果是显式布尔代理。
struct ProxyElement {
    int value;

    ConditionResult operator==(int key) const { return {value == key}; }
};

/// 仅提供基本遍历操作，不声明标准 iterator_traits。
struct BasicIterator {
    const ProxyElement *current;

    const ProxyElement &operator*() const { return *current; }

    BasicIterator &operator++() {
        ++current;
        return *this;
    }

    ConditionResult operator!=(const BasicIterator &other) const {
        return {current != other.current};
    }
};

/// 保存外部只读元素的边界，以无 traits 的迭代器提供遍历。
struct BasicRange {
    const ProxyElement *first;
    const ProxyElement *last;

    BasicIterator begin() const { return {first}; }

    BasicIterator end() const { return {last}; }
};

/// 与指针起点不同类型的终点，不能直接传给 std::find。
struct PointerSentinel {
    const int *last;
};

bool operator!=(const int *current, const PointerSentinel &sentinel) {
    return current != sentinel.last;
}

/// 使用异构终点的只读范围，元素存储由调用方持有。
struct SentinelRange {
    const int *first;
    const int *last;

    const int *begin() const { return first; }

    PointerSentinel end() const { return {last}; }
};

/// 只能遍历可变对象的范围，不满足 contains 的只读契约。
struct MutableRange {
    int *begin() { return nullptr; }

    int *end() { return nullptr; }
};

/// 支持比较与解引用，但缺少递增，不能完成扫描。
struct NonIncrementableIterator {
    const int *current;

    const int &operator*() const { return *current; }

    bool operator!=(const NonIncrementableIterator &other) const {
        return current != other.current;
    }
};

/// 提供不完整迭代器的范围，仅用于编译期拒绝测试。
struct NonIncrementableRange {
    NonIncrementableIterator begin() const { return {nullptr}; }

    NonIncrementableIterator end() const { return {nullptr}; }
};

/// 不可隐式转换成 int 的异构查询键。
struct IntQuery {
    int value;
};

/// 沿用十位数分组的键等价，同时允许异构查询。
struct TransparentGroupLess {
    using is_transparent = void;

    bool operator()(int left, int right) const {
        return left / 10 < right / 10;
    }

    bool operator()(int left, const IntQuery &right) const {
        return (*this)(left, right.value);
    }

    bool operator()(const IntQuery &left, int right) const {
        return (*this)(left.value, right);
    }
};

}  // namespace

TEST(ContainsTest, VectorTest) {
    std::vector<int> vec = {1, 2, 3, 4, 5};
    EXPECT_TRUE(mental1104::contains(vec, 3));   // 测试元素 3 存在
    EXPECT_FALSE(mental1104::contains(vec, 6));  // 测试元素 6 不存在
}

TEST(ContainsTest, ListTest) {
    std::list<std::string> str_list = {"apple", "banana", "cherry"};
    EXPECT_TRUE(
        mental1104::contains(str_list, "banana"));  // 测试字符串 "banana" 存在
    EXPECT_FALSE(mental1104::contains(str_list,
        "orange"));  // 测试字符串 "orange" 不存在
}

TEST(ContainsTest, SetTest) {
    std::set<int> int_set = {10, 20, 30, 40};
    EXPECT_TRUE(mental1104::contains(int_set, 30));  // 测试元素 30 存在
    EXPECT_FALSE(mental1104::contains(int_set, 50));  // 测试元素 50 不存在
}

TEST(ContainsTest, MapTest) {
    std::map<int, std::string> num_map = {{1, "one"}, {2, "two"}, {3, "three"}};
    EXPECT_TRUE(mental1104::contains(num_map, 2));   // 测试键 2 存在
    EXPECT_FALSE(mental1104::contains(num_map, 4));  // 测试键 4 不存在
}

TEST(ContainsTest, EmptyContainerTest) {
    std::vector<int> empty_vec;
    EXPECT_FALSE(mental1104::contains(empty_vec, 1));  // 测试空容器，元素不存在
}

TEST(ContainsTest, UnorderedMapTest) {
    const std::unordered_map<int, int> values = {{1, 99}};
    EXPECT_TRUE(mental1104::contains(values, 1));
    EXPECT_FALSE(mental1104::contains(values, 99));
}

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

TEST(ContainsTest, StringCharacterLookupUsesElementSemantics) {
    const std::string text("Ab\0C", 4);
    EXPECT_TRUE(mental1104::contains(text, 'b'));
    EXPECT_TRUE(mental1104::contains(text, '\0'));
    EXPECT_FALSE(mental1104::contains(text, 'x'));
}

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

TEST(ContainsTest, RejectsInvalidScansAtCompileTime) {
    static_assert(!decltype(can_query<std::stack<int>, int>(0))::value,
        "stack must not appear queryable");
    static_assert(
        !decltype(can_query<std::vector<NonComparable>, NonComparable>(
            0))::value,
        "non-comparable elements must not appear queryable");
    static_assert(!decltype(can_query<MutableRange, int>(0))::value,
        "mutable-only ranges must not appear queryable");
    static_assert(!decltype(can_query<NonIncrementableRange, int>(0))::value,
        "non-incrementable ranges must not appear queryable");
    SUCCEED();  // 编译期断言验证公开 API 的拒绝行为。
}

TEST(ContainsTest, StandardIteratorsRetainStdFindBackend) {
    using Iterator = std::vector<int>::const_iterator;
    using ForwardIterator = std::forward_list<int>::const_iterator;
    static_assert(
        mental1104::detail::ContainsUseStdFind<Iterator, Iterator, int>::value,
        "vector must retain std::find");
    static_assert(mental1104::detail::ContainsUseStdFind<ForwardIterator,
                      ForwardIterator, int>::value,
        "forward iterators must retain std::find");
    static_assert(mental1104::detail::ContainsUseStdFind<const int *,
                      const int *, int>::value,
        "pointers must retain std::find");

    const std::forward_list<int> values = {1, 3, 5};
    EXPECT_TRUE(mental1104::contains(values, 3));
    EXPECT_FALSE(mental1104::contains(values, 4));
    const std::vector<bool> flags = {false, true};
    EXPECT_TRUE(mental1104::contains(flags, true));
    EXPECT_FALSE(mental1104::contains(std::vector<bool>{}, true));
}

TEST(ContainsTest, BasicIteratorsUseFallback) {
    static_assert(!mental1104::detail::ContainsUseStdFind<BasicIterator,
                      BasicIterator, int>::value,
        "iterators without traits must use basic traversal");
    static_assert(decltype(can_query<BasicRange, int>(0))::value,
        "basic traversal must be queryable");
    const ProxyElement values[] = {{1}, {3}, {5}};
    const BasicRange range = {values, values + 3};
    EXPECT_TRUE(mental1104::contains(range, 3));
    EXPECT_FALSE(mental1104::contains(range, 4));
    EXPECT_FALSE(mental1104::contains(BasicRange{values, values}, 1));
}

TEST(ContainsTest, HeterogeneousSentinelsUseFallback) {
    static_assert(!mental1104::detail::ContainsUseStdFind<const int *,
                      PointerSentinel, int>::value,
        "heterogeneous endpoints must use basic traversal");
    const int values[] = {1, 3, 5};
    const SentinelRange range = {values, values + 3};
    EXPECT_TRUE(mental1104::contains(range, 3));
    EXPECT_FALSE(mental1104::contains(range, 4));
    EXPECT_FALSE(mental1104::contains(SentinelRange{values, values}, 1));
}

TEST(ContainsTest, ExplicitBooleanEqualityUsesFallback) {
    using Iterator = std::vector<ProxyElement>::const_iterator;
    static_assert(
        !mental1104::detail::ContainsUseStdFind<Iterator, Iterator, int>::value,
        "explicit boolean equality must use basic traversal");
    const std::vector<ProxyElement> values = {{1}, {3}, {5}};
    EXPECT_TRUE(mental1104::contains(values, 3));
    EXPECT_FALSE(mental1104::contains(values, 4));
}

TEST(ContainsTest, HeterogeneousLookupRetainsMemberFind) {
    const std::set<int, TransparentGroupLess> values = {12, 25};
    static_assert(decltype(can_query<decltype(values), IntQuery>(0))::value,
        "transparent member find must accept heterogeneous keys");
    EXPECT_TRUE(mental1104::contains(values, IntQuery{19}));
    EXPECT_FALSE(mental1104::contains(values, IntQuery{30}));
}
