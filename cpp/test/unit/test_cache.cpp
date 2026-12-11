#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "mental1104/core/cache.h"
#include "mental1104/logging/adapters/cache_printer.h"

// 首例：只包装函数，类型和默认容量自动确定；用调用次数验证实际命中。
TEST(FunctionCache, MinimalCompleteUsage) {
    int calls = 0;
    auto cached = mental1104::make_lru_cache([&](int x) {
        ++calls;
        return x * 2;
    });
    EXPECT_EQ(cached(42), 84);
    EXPECT_EQ(cached(42), 84);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(cached.cache_info().maxsize, 128u);
    EXPECT_EQ(cached.cache_info().hits, 1u);
    auto lfu = mental1104::make_lfu_cache([](int x) { return x * 2; });
    EXPECT_EQ(lfu(42), 84);
    EXPECT_EQ(lfu(42), 84);
    EXPECT_EQ(lfu.cache_info().maxsize, 128u);
    EXPECT_EQ(lfu.cache_info().hits, 1u);
}

namespace {
int twice(int x) { return x * 2; }
int overloaded(int x) { return x * 2; }
double overloaded(double x) { return x * 2; }
struct Functor {
    int operator()(int x) const { return x * 2; }
};
struct Overloaded {
    int operator()(int x) const { return x * 2; }
    double operator()(double x) const { return x; }
};
struct MoveOnly {
    std::unique_ptr<int> factor;
    MoveOnly() : factor(new int(2)) {}
    MoveOnly(MoveOnly&&) = default;
    MoveOnly(const MoveOnly&) = delete;
    int operator()(int x) { return x * *factor; }
};
struct Value {
    int value;
    explicit Value(int n) : value(n) {}
};
struct FaultValue {
    static bool fail;
    int value;
    explicit FaultValue(int n) : value(n) {}
    FaultValue(const FaultValue& v) : value(v.value) {
        if (fail) throw std::runtime_error("value copy");
    }
};
bool FaultValue::fail = false;
struct CustomKey {
    int n;
};  // 故意不定义 operator<、operator== 和输出运算符。
struct Extract {
    CustomKey operator()(int n) const { return CustomKey{n % 10}; }
};
struct Hash {
    std::shared_ptr<bool> fail;
    explicit Hash(std::shared_ptr<bool> f) : fail(f) {}
    std::size_t operator()(const CustomKey& k) const {
        if (*fail) throw std::runtime_error("hash");
        return static_cast<std::size_t>(k.n);
    }
};
struct Equal {
    bool operator()(const CustomKey& a, const CustomKey& b) const {
        return a.n == b.n;
    }
};
// 不靠 sleep 排序：阻塞业务函数，确保所有 miss 同时在途。
struct Gate {
    std::mutex mutex;
    std::condition_variable changed;
    int entered = 0;
    bool released = false;
    int enter() {
        std::unique_lock<std::mutex> lock(mutex);
        int id = ++entered;
        changed.notify_all();
        changed.wait(lock, [&] { return released; });
        return id;
    }
    void wait(int count) {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return entered >= count; });
    }
    void release() {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        changed.notify_all();
    }
};
template <typename P>
class CachePolicyTest : public ::testing::Test {};
typedef ::testing::Types<mental1104::cache_detail::LRU,
    mental1104::cache_detail::LFU, mental1104::cache_detail::Unlimited>
    Policies;
TYPED_TEST_SUITE(CachePolicyTest, Policies);
}  // namespace

TEST(FunctionCache, CallableFormsAndExplicitDisambiguation) {
    auto f = mental1104::make_lru_cache(twice);
    static_assert(std::is_same<decltype(f),
                      mental1104::cache_detail::MemoizedFunction<int (*)(int),
                          int(int), mental1104::cache_detail::LRU>>::value,
        "automatic factories retain the concrete function pointer");
    auto p = mental1104::make_lfu_cache(&twice);
    auto o = mental1104::make_cache(Functor());
    // std::function 由调用方主动选择，缓存不再强制类型擦除。
    std::function<int(int)> function = twice;
    auto s = mental1104::make_cache(function);
    auto object =
        mental1104::make_lru_cache(2, [](int x) { return Overloaded()(x); });
    auto pointer = static_cast<int (*)(int)>(overloaded);
    auto free_overload = mental1104::make_lru_cache(2, pointer);
    auto default_overload = mental1104::make_lfu_cache(pointer);
    auto unlimited_overload = mental1104::make_cache(pointer);
    EXPECT_EQ(f(3) + p(3) + o(3) + s(3) + object(3) + free_overload(3) +
                  default_overload(3) + unlimited_overload(3),
        48);
    EXPECT_EQ(overloaded(1.5), 3.0);
    auto moved_callable = mental1104::make_lru_cache(MoveOnly());
    EXPECT_EQ(moved_callable(3), 6);
}

TYPED_TEST(CachePolicyTest, OwnershipMoveReferencesAndNonDefaultValue) {
    typedef mental1104::cache_detail::MemoizedFunction<
        std::function<Value(const std::string&, int)>,
        Value(const std::string&, int), TypeParam>
        Cache;
    int calls = 0;
    Cache cached(2, [&](const std::string& text, int x) {
        ++calls;
        return Value(static_cast<int>(text.size()) + x);
    });
    static_assert(!std::is_copy_constructible<Cache>::value, "no unsafe copy");
    static_assert(
        !std::is_copy_assignable<Cache>::value, "no unsafe assignment");
    EXPECT_EQ(cached(std::string("abc"), 2).value, 5);
    Cache moved(std::move(cached));
    EXPECT_EQ(moved(std::string("abc"), 2).value, 5);
    EXPECT_EQ(calls, 1);
    EXPECT_THROW(cached.cache_info(), std::logic_error);
    Cache target(2, [](const std::string&, int) { return Value(0); });
    target = std::move(moved);
    EXPECT_EQ(target("abc", 2).value, 5);
    EXPECT_THROW(moved("abc", 2), std::logic_error);
}

TEST(FunctionCache, ZeroAndMultipleArgumentsAndMovedInput) {
    int calls = 0;
    auto zero = mental1104::make_cache([&] { return ++calls; });
    EXPECT_EQ(zero(), 1);
    EXPECT_EQ(zero(), 1);
    EXPECT_TRUE(zero.cache_erase());
    EXPECT_EQ(zero(), 2);
    auto multiple = mental1104::make_cache(
        [](std::string text, int n) { return text + std::to_string(n); });
    EXPECT_EQ(multiple(std::string("abc"), 42), "abc42");
    EXPECT_EQ(multiple(std::string("abc"), 42), "abc42");
    EXPECT_EQ(multiple.cache_info().hits, 1u);
}

TYPED_TEST(CachePolicyTest, CustomKeyHashEqualityAndFailureRecovery) {
    std::shared_ptr<bool> fail(new bool(false));
    typedef mental1104::cache_detail::MemoizedFunction<std::function<int(int)>,
        int(int), TypeParam, Extract, Hash, Equal>
        Cache;
    int calls = 0;
    Cache cached(
        2,
        [&](int n) {
            ++calls;
            return n;
        },
        Extract(), Hash(fail), Equal());
    EXPECT_EQ(cached(1), 1);
    EXPECT_EQ(cached(11), 1);
    EXPECT_EQ(calls, 1);
    *fail = true;
    EXPECT_THROW(cached(2), std::runtime_error);
    EXPECT_THROW(cached.cache_erase(1), std::runtime_error);
    *fail = false;
    EXPECT_EQ(cached(1), 1);
    EXPECT_TRUE(cached.cache_erase(21));
    EXPECT_EQ(cached(11), 11);
}

TEST(FunctionCache, CustomFactory) {
    auto cached = mental1104::make_lru_cache(2, twice, Extract(),
        Hash(std::shared_ptr<bool>(new bool(false))), Equal());
    EXPECT_EQ(cached(1), 2);
    EXPECT_EQ(cached(11), 2);
    EXPECT_EQ(mental1104::detail::to_string(cached),
        "{hits: 1, misses: 1, currsize: 1, maxsize: 2}");
}

TEST(FunctionCache, EvictionOrder) {
    int lru_calls = 0, lfu_calls = 0;
    auto lru = mental1104::make_lru_cache(2, [&](int n) {
        ++lru_calls;
        return n;
    });
    auto lfu = mental1104::make_lfu_cache(2, [&](int n) {
        ++lfu_calls;
        return n;
    });
    lru(1);
    lru(2);
    lru(1);
    lru(3);
    lru(1);
    EXPECT_EQ(lru_calls, 3);
    lru(2);
    EXPECT_EQ(lru_calls, 4);
    lfu(1);
    lfu(2);
    lfu(1);
    lfu(2);
    lfu(3);  // 同频率淘汰较早访问的 1。
    lfu(2);
    EXPECT_EQ(lfu_calls, 3);
    lfu(1);
    EXPECT_EQ(lfu_calls, 4);
    lfu(2);  // 频率最高的 2 保留。
    EXPECT_EQ(lfu_calls, 4);
}

TEST(FunctionCache, LFUBucketsAndSaturation) {
    // 使用同一策略的窄频率类型实际跨越边界，不依赖不可达的 size_t 次调用。
    mental1104::cache_detail::OrderedPolicy<int, int, std::hash<int>,
        std::equal_to<int>, true, unsigned char>
        policy{std::hash<int>(), std::equal_to<int>()};
    mental1104::cache_detail::RetiredValues<int> retired;
    policy.insert(1, std::shared_ptr<const int>(new int(1)), 2, retired);
    policy.insert(2, std::shared_ptr<const int>(new int(2)), 2, retired);
    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(*policy.find(1), 1);
        EXPECT_LE(policy.bucket_count(), policy.size());
    }
    for (int i = 0; i < 1000; ++i) policy.find(2);
    policy.insert(3, std::shared_ptr<const int>(new int(3)), 2, retired);
    EXPECT_FALSE(policy.find(1));  // 饱和同频率按 LRU 淘汰。
    EXPECT_TRUE(policy.find(2));
    EXPECT_TRUE(policy.erase(2, retired));
    EXPECT_EQ(policy.bucket_count(), 1u);
    EXPECT_TRUE(policy.erase(3, retired));
    EXPECT_EQ(policy.bucket_count(), 0u);
}

TEST(FunctionCache, ZeroCapacityAndUnlimited) {
    int calls = 0;
    auto lru =
        mental1104::make_lru_cache(0, [&](int n) { return ++calls + n; });
    auto lfu =
        mental1104::make_lfu_cache(0, [&](int n) { return ++calls + n; });
    EXPECT_EQ(lru(0), 1);
    EXPECT_EQ(lru(0), 2);
    EXPECT_EQ(lfu(0), 3);
    EXPECT_EQ(lfu(0), 4);
    EXPECT_EQ(lfu.cache_info().currsize, 0u);
    EXPECT_EQ(lfu.cache_info().misses, 2u);
    auto unlimited = mental1104::make_cache(twice);
    for (int i = 0; i < 500; ++i) unlimited(i);
    EXPECT_EQ(unlimited.cache_info().currsize, 500u);
    EXPECT_TRUE(unlimited.cache_info().unbounded);
    EXPECT_EQ(unlimited.cache_info().policy_buckets, 0u);
}

TYPED_TEST(CachePolicyTest, BusinessAndValueExceptions) {
    bool fail = true;
    typedef mental1104::cache_detail::MemoizedFunction<
        std::function<FaultValue(int)>, FaultValue(int), TypeParam>
        Cache;
    Cache cached(1, [&](int n) {
        if (fail) throw std::runtime_error("business");
        return FaultValue(n);
    });
    EXPECT_THROW(cached(1), std::runtime_error);
    EXPECT_EQ(cached.cache_info().misses, 1u);
    EXPECT_EQ(cached.cache_info().currsize, 0u);
    fail = false;
    EXPECT_EQ(cached(1).value, 1);
    FaultValue::fail = true;
    EXPECT_THROW(cached(1), std::runtime_error);  // 命中结果复制失败。
    EXPECT_THROW(cached(2), std::runtime_error);  // 插入前结果复制失败。
    FaultValue::fail = false;
    EXPECT_EQ(cached(1).value, 1);
    EXPECT_EQ(cached.cache_info().currsize, 1u);
    EXPECT_EQ(cached(2).value, 2);
    EXPECT_EQ(cached(2).value, 2);
}

TYPED_TEST(CachePolicyTest, StatisticsClearEraseAndRecursion) {
    typedef mental1104::cache_detail::MemoizedFunction<std::function<int(int)>,
        int(int), TypeParam>
        Cache;
    Cache* self = NULL;
    Cache cached(128,
        [&](int n) { return n < 2 ? n : (*self)(n - 1) + (*self)(n - 2); });
    self = &cached;
    EXPECT_EQ(cached(12), 144);
    EXPECT_EQ(cached.cache_info().misses, 13u);
    EXPECT_EQ(cached.cache_info().currsize, 13u);
    EXPECT_TRUE(cached.cache_erase(12));
    EXPECT_FALSE(cached.cache_erase(12));
    EXPECT_EQ(cached.cache_info().currsize, 12u);
    cached.cache_clear();
    EXPECT_EQ(cached.cache_info().hits, 0u);
    EXPECT_EQ(cached.cache_info().misses, 0u);
    EXPECT_EQ(cached.cache_info().currsize, 0u);
}

TYPED_TEST(CachePolicyTest, ConcurrentMissAndHit) {
    Gate gate;
    typedef mental1104::cache_detail::MemoizedFunction<std::function<int(int)>,
        int(int), TypeParam>
        Cache;
    Cache cached(8, [&](int) { return gate.enter(); });
    std::future<int> a =
        std::async(std::launch::async, [&] { return cached(1); });
    std::future<int> b =
        std::async(std::launch::async, [&] { return cached(1); });
    gate.wait(2);  // 同 Key 的两个业务调用都能进入，证明没有持锁执行。
    gate.release();
    int av = a.get(), bv = b.get();
    EXPECT_NE(av, bv);
    int winner = cached(1);
    EXPECT_TRUE(winner == av || winner == bv);
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
        threads.emplace_back([&] {
            for (int j = 0; j < 100; ++j) EXPECT_EQ(cached(1), winner);
        });
    for (auto& t : threads) t.join();
    EXPECT_EQ(cached.cache_info().misses, 2u);
    EXPECT_EQ(cached.cache_info().hits, 801u);
    EXPECT_EQ(cached.cache_info().currsize, 1u);
}

TYPED_TEST(CachePolicyTest, InFlightInvalidationAndDifferentKeys) {
    typedef mental1104::cache_detail::MemoizedFunction<std::function<int(int)>,
        int(int), TypeParam>
        Cache;
    for (int clear = 0; clear < 2; ++clear) {
        Gate gate;
        Cache cached(2, [&](int) { return gate.enter(); });
        auto a = std::async(std::launch::async, [&] { return cached(1); });
        auto b = std::async(std::launch::async, [&] { return cached(2); });
        gate.wait(2);  // 不同 Key 并行执行。
        if (clear)
            cached.cache_clear();
        else
            EXPECT_FALSE(cached.cache_erase(1));
        gate.release();
        EXPECT_GT(a.get(), 0);
        EXPECT_GT(b.get(), 0);
        EXPECT_EQ(cached.cache_info().currsize, 0u);
        EXPECT_EQ(cached.cache_info().misses, clear ? 0u : 2u);
        EXPECT_GT(cached(1), 0);
        EXPECT_EQ(cached.cache_info().currsize, 1u);
    }
}

TYPED_TEST(CachePolicyTest, ConcurrentManagementAndEviction) {
    typedef mental1104::cache_detail::MemoizedFunction<std::function<int(int)>,
        int(int), TypeParam>
        Cache;
    Cache cached(8, [](int n) { return n * 2; });
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back([&, i] {
            for (int j = 0; j < 500; ++j) {
                const int key = (j + i) % 32;
                EXPECT_EQ(cached(key), key * 2);
                if (j % 17 == 0) cached.cache_erase(key);
                if (j % 127 == 0) cached.cache_clear();
                EXPECT_FALSE(mental1104::detail::to_string(cached).empty());
                auto info = cached.cache_info();
                EXPECT_LE(info.policy_buckets, info.currsize);
                if (!TypeParam::unbounded) EXPECT_LE(info.currsize, 8u);
            }
        });
    for (auto& thread : threads) thread.join();
}

TEST(FunctionCache, OwningKeyForMoveOnlyInput) {
    int calls = 0;
    auto cached = mental1104::make_lru_cache(
        2,
        [&](std::unique_ptr<int> value) {
            ++calls;
            return *value * 2;
        },
        [](const std::unique_ptr<int>& value) { return *value; },
        std::hash<int>());
    EXPECT_EQ(cached(std::unique_ptr<int>(new int(21))), 42);
    EXPECT_EQ(cached(std::unique_ptr<int>(new int(21))), 42);
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(cached.cache_erase(std::unique_ptr<int>(new int(21))));
}

TEST(FunctionCache, DefaultHashAndCustomKeyWithDefaultCapacity) {
    int lru_calls = 0, lfu_calls = 0;
    auto lru = mental1104::make_lru_cache(
        [&](int n) {
            ++lru_calls;
            return n;
        },
        [](int n) { return n % 10; });
    EXPECT_EQ(lru(1), 1);
    EXPECT_EQ(lru(11), 1);
    EXPECT_EQ(lru_calls, 1);
    EXPECT_EQ(lru.cache_info().maxsize, 128u);
    auto lfu = mental1104::make_lfu_cache(
        [&](const std::string& text) {
            ++lfu_calls;
            return text.size();
        },
        [](const std::string& text) { return text.substr(0, 1); });
    EXPECT_EQ(lfu("abc"), 3u);
    EXPECT_EQ(lfu("also"), 3u);
    EXPECT_EQ(lfu_calls, 1);
    EXPECT_EQ(lfu.cache_info().maxsize, 128u);
    auto tuple = mental1104::make_cache(
        twice, [](int n) { return std::make_tuple(n % 10, 42); });
    EXPECT_EQ(tuple(1), 2);
    EXPECT_EQ(tuple(11), 2);
    EXPECT_EQ(tuple.cache_info().hits, 1u);
    auto explicit_capacity = mental1104::make_lfu_cache(
        2, twice, [](int n) { return std::to_string(n % 10); });
    EXPECT_EQ(explicit_capacity(1), 2);
    EXPECT_EQ(explicit_capacity(11), 2);
    EXPECT_EQ(explicit_capacity.cache_info().maxsize, 2u);
    auto custom = mental1104::make_lru_cache(twice, Extract(),
        Hash(std::shared_ptr<bool>(new bool(false))), Equal());
    EXPECT_EQ(custom(1), 2);
    EXPECT_EQ(custom(11), 2);
    EXPECT_EQ(custom.cache_info().maxsize, 128u);
}

TEST(FunctionCache, RejectsEmptyCallableAtConstruction) {
    int (*pointer)(int) = NULL;
    std::function<int(int)> function;
    EXPECT_THROW(mental1104::make_lru_cache(pointer), std::invalid_argument);
    EXPECT_THROW(mental1104::make_lfu_cache(0, pointer), std::invalid_argument);
    EXPECT_THROW(mental1104::make_cache(pointer), std::invalid_argument);
    EXPECT_THROW(
        mental1104::make_lru_cache(0, function), std::invalid_argument);
    EXPECT_THROW(mental1104::make_lfu_cache(function), std::invalid_argument);
    EXPECT_THROW(mental1104::make_cache(function), std::invalid_argument);
    // 普通对象不需要 bool 转换；有效 std::function 继续作为具体 Callable 存储。
    auto valid = mental1104::make_cache(Functor());
    EXPECT_EQ(valid(21), 42);
#if M1104_HAS_CXX17
    int (*noexcept_pointer)(int) noexcept = nullptr;
    EXPECT_THROW(
        mental1104::make_cache(noexcept_pointer), std::invalid_argument);
#endif
}
