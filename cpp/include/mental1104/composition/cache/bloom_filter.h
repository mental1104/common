#ifndef __MENTAL1104_BLOOM_FILTER
#define __MENTAL1104_BLOOM_FILTER
// walkthrough: done
#include <cmath>
#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "mental1104/core/concurrency/lock/shared_mutex.h"
#include "mental1104/foundation/std/environment/compiler_support.h"

namespace mental1104 {
namespace detail {
/// 与 Key/Hash 无关的 Bloom filter 参数，具体算法由已编译核心计算。
struct BloomFilterParameters {
    std::size_t bit_count;
    std::size_t hash_count;
};
BloomFilterParameters bloom_filter_parameters(
    std::size_t expected_count, double false_positive_rate);
}  // namespace detail
}  // namespace mental1104

/// 支持调用方 Key/Hash 的通用 Bloom filter，参数计算由库提供。
// Hash 默认是 std::hash<Key>，可替换为自定义哈希（要求可调用且返回 size_t）。
// 要求 Key 可被 Hash 处理（例如 std::hash<Key> 有特化或自定义 Hash 支持）。
// 最小示例（特化 std::hash 或自定义 Hash）：
// struct Foo { int x; };
// namespace std { template<> struct hash<Foo> {
//   size_t operator()(const Foo &f) const noexcept { return
//   std::hash<int>()(f.x); }
// }; }
// struct FooHash { size_t operator()(const Foo &f) const noexcept {
//   return std::hash<int>()(f.x);
// } };
// BasicBloomFilter<Foo, FooHash> bf(n, p);
template <typename Key, typename Hash = std::hash<Key>>
class BasicBloomFilter {
public:
    using key_type = Key;
    using hash_type = Hash;

protected:
    std::size_t m;                // 位数组大小
    std::size_t k;                // 哈希函数个数
    std::vector<bool> bit_array;  // 位数组
    hash_type hash_fn;            // 针对 Key 的哈希函数对象

    std::size_t hash(const key_type &key, std::size_t seed) const {
        std::size_t h = hash_fn(key);
        // 和你原先的写法保持一致：XOR + 一个固定常数
        // 这是简单的 hash mix：用 seed*常数扰动基础 hash；常数 0x5bd1e995 来自
        // MurmurHash2 的 mix 思路。 作用：用一个基础 hash 派生近似独立的 k
        // 个索引，改善分布/降低相关性，避免每次都重新计算昂贵哈希。 可参考
        // Kirsch/Mitzenmacher 2006 "Less Hashing, Same
        // Performance"（双重哈希派生 k 个下标）。
        return (h ^ (seed * 0x5bd1e995u)) % m;
    }

public:
    explicit BasicBloomFilter(
        std::size_t n, double p, const hash_type &hash = hash_type())
        : m(0), k(0), bit_array(), hash_fn(hash) {
        const auto parameters =
            mental1104::detail::bloom_filter_parameters(n, p);
        this->m = parameters.bit_count;
        this->k = parameters.hash_count;
        this->bit_array.assign(this->m, false);
    }

    void insert(const key_type &key) {
        for (std::size_t i = 0; i < k; ++i) {
            std::size_t index = hash(key, i);
            bit_array[index] = true;
        }
    }

    bool contains(const key_type &key) const {
        for (std::size_t i = 0; i < k; ++i) {
            std::size_t index = hash(key, i);
            if (!bit_array[index]) {
                return false;  // 只要有一个 bit 为 0，则一定不存在
            }
        }
        return true;  // 可能存在（存在误判）
    }

    std::size_t getM() const { return m; }
    std::size_t getK() const { return k; }
    const std::vector<bool> &getBitArray() const { return bit_array; }
};

// 对外仍然暴露原来的 BloomFilter（字符串版）
// 原有所有代码、单测继续用 BloomFilter 就行
using BloomFilter = BasicBloomFilter<std::string, std::hash<std::string>>;

// 粗粒度“大锁”版本：一把 shared_mutex 包整个 BloomFilter
// 1. 读（contains）用 shared_lock，可并发
// 2. 写（insert）用 unique_lock，串行
//
// 模板版包装：可用于任意 BasicBloomFilter<Key, Hash>
template <typename Key, typename Hash = std::hash<Key>>
class CoarseLockBloomFilter {
public:
    using key_type = Key;
    using hash_type = Hash;
    using underlying_type = BasicBloomFilter<Key, Hash>;

    explicit CoarseLockBloomFilter(
        std::size_t n, double p, const hash_type &hash = hash_type())
        : bf_(n, p, hash) {}

    CoarseLockBloomFilter(const CoarseLockBloomFilter &) = delete;
    CoarseLockBloomFilter &operator=(const CoarseLockBloomFilter &) = delete;

    CoarseLockBloomFilter(CoarseLockBloomFilter &&other) noexcept {
        std::unique_lock<mental1104::detail::shared_mutex_t> lk_other(
            other.mutex_);
        bf_ = std::move(other.bf_);
    }

    CoarseLockBloomFilter &operator=(CoarseLockBloomFilter &&other) noexcept {
        if (this == &other) return *this;
        // 避免死锁：按地址排序上锁
        CoarseLockBloomFilter *first = this < &other ? this : &other;
        CoarseLockBloomFilter *second = this < &other ? &other : this;
        // std::unique_lock 是 C++11 引入的（<mutex>）。
        std::unique_lock<mental1104::detail::shared_mutex_t> lk1(first->mutex_);
        std::unique_lock<mental1104::detail::shared_mutex_t> lk2(
            second->mutex_);
        bf_ = std::move(other.bf_);
        return *this;
    }

    void insert(const key_type &key) {
        std::unique_lock<mental1104::detail::shared_mutex_t> lk(mutex_);
        bf_.insert(key);
    }

    bool contains(const key_type &key) const {
        mental1104::detail::shared_lock_t<mental1104::detail::shared_mutex_t>
            lk(mutex_);
        return bf_.contains(key);
    }

    std::size_t getM() const {
        mental1104::detail::shared_lock_t<mental1104::detail::shared_mutex_t>
            lk(mutex_);
        return bf_.getM();
    }

    std::size_t getK() const {
        mental1104::detail::shared_lock_t<mental1104::detail::shared_mutex_t>
            lk(mutex_);
        return bf_.getK();
    }

    std::vector<bool> getBitArraySnapshot() const {
        mental1104::detail::shared_lock_t<mental1104::detail::shared_mutex_t>
            lk(mutex_);
        // 返回一份拷贝，避免把内部引用暴露出去引起 data race
        return bf_.getBitArray();
    }

    template <typename Fn>
    auto with_lock(Fn &&fn) -> decltype(std::forward<Fn>(fn)(
                                std::declval<underlying_type &>())) {
        std::unique_lock<mental1104::detail::shared_mutex_t> lk(mutex_);
        return std::forward<Fn>(fn)(bf_);
    }

    template <typename Fn>
    auto with_shared_lock(Fn &&fn) const
        -> decltype(std::forward<Fn>(fn)(
            std::declval<const underlying_type &>())) {
        mental1104::detail::shared_lock_t<mental1104::detail::shared_mutex_t>
            lk(mutex_);
        return std::forward<Fn>(fn)(bf_);
    }

private:
    mutable mental1104::detail::shared_mutex_t mutex_;
    underlying_type bf_;
};

// 常用：字符串版粗粒度锁 BloomFilter
// 用法：CoarseLockStringBloomFilter bf(n, p); 和原来 BloomFilter 一样用
// insert/contains
using CoarseLockStringBloomFilter =
    CoarseLockBloomFilter<std::string, std::hash<std::string>>;

// 如果你想保持命名风格，也可以再别名一个更短的名字：
// using CLBloomFilter = CoarseLockStringBloomFilter;

#endif  // __MENTAL1104_BLOOM_FILTER
