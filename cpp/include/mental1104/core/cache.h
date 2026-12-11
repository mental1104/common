#ifndef MENTAL1104_CORE_CACHE_H
#define MENTAL1104_CORE_CACHE_H

#include <functional>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include "mental1104/std/callable_traits.h"

namespace mental1104 {
namespace cache_detail {
template <typename Tuple, std::size_t N>
struct TupleHasher {
    static void append(std::size_t& seed, const Tuple& t) {
        TupleHasher<Tuple, N - 1>::append(seed, t);
        typedef typename std::tuple_element<N - 1, Tuple>::type Element;
        seed ^= std::hash<Element>()(std::get<N - 1>(t)) + 0x9e3779b9u +
                (seed << 6) + (seed >> 2);
    }
};
template <typename Tuple>
struct TupleHasher<Tuple, 0> {
    static void append(std::size_t&, const Tuple&) {}
};
}  // namespace cache_detail

/// 库内元组哈希，不向 std 注入 tuple 特化；元素必须支持 std::hash。
struct TupleHash {
    template <typename... T>
    std::size_t operator()(const std::tuple<T...>& key) const {
        std::size_t seed = 0;
        cache_detail::TupleHasher<std::tuple<T...>, sizeof...(T)>::append(
            seed, key);
        return seed;
    }
};

/// 默认键复制参数的 decay 类型。裸指针、reference_wrapper、非拥有视图只保留
/// 身份/视图，不复制所指内容；这类输入应显式提供拥有数据的 Key Extractor。
struct TupleKey {
    template <typename... T>
    std::tuple<typename std::decay<T>::type...> operator()(
        const T&... args) const {
        return std::tuple<typename std::decay<T>::type...>(args...);
    }
};

/// maxsize == size_t 最大值且 unbounded == true 表示无限容量。
struct CacheInfo {
    std::size_t hits, misses, currsize, maxsize;
    bool unbounded;
    // 策略诊断：无限缓存为 0，有限缓存不超过 currsize。
    std::size_t policy_buckets;
};

namespace cache_detail {
// 侵入式条目链避免命中时复制 Key。桶按频率递增，桶内从新到旧；
// LRU 仅使用频率 1 的单桶。所有可能抛出的分配/哈希先于链结构提交。
template <typename K, typename V, typename H, typename E, bool LFU,
    typename Frequency = std::size_t>
class OrderedPolicy {
    struct Node;
    struct Bucket {
        Frequency frequency;
        Node *head, *tail;
        explicit Bucket(Frequency f) : frequency(f), head(NULL), tail(NULL) {}
    };
    typedef typename std::list<Bucket>::iterator BucketIt;
    struct Node {
        K key;
        std::shared_ptr<const V> value;
        Node *prev, *next;
        BucketIt bucket;
        Node(const K& k, std::shared_ptr<const V> v)
            : key(k), value(std::move(v)), prev(NULL), next(NULL) {}
    };
    typedef std::unordered_map<K, std::unique_ptr<Node>, H, E> Index;
    Index index;
    std::list<Bucket> buckets;

    void unlink(Node* n) noexcept {
        Bucket& b = *n->bucket;
        if (n->prev)
            n->prev->next = n->next;
        else
            b.head = n->next;
        if (n->next)
            n->next->prev = n->prev;
        else
            b.tail = n->prev;
    }
    void link(Node* n, BucketIt b) noexcept {
        n->bucket = b;
        n->prev = NULL;
        n->next = b->head;
        if (b->head)
            b->head->prev = n;
        else
            b->tail = n;
        b->head = n;
    }
    void touch(Node* n) {
        BucketIt old = n->bucket, target = old;
        if (LFU && old->frequency != std::numeric_limits<Frequency>::max()) {
            ++target;
            const Frequency next = static_cast<Frequency>(old->frequency + 1);
            if (target == buckets.end() || target->frequency != next)
                target = buckets.emplace(target, next);
        }
        // 饱和后按同频率 LRU 更新，不回绕；不创建空桶。
        unlink(n);
        link(n, target);
        if (old != target && !old->head) buckets.erase(old);
    }

public:
    OrderedPolicy(H h, E e) : index(0, std::move(h), std::move(e)) {}
    OrderedPolicy(const OrderedPolicy&) = delete;
    OrderedPolicy& operator=(const OrderedPolicy&) = delete;
    std::size_t size() const { return index.size(); }
    std::size_t bucket_count() const { return buckets.size(); }
    std::shared_ptr<const V> find(const K& key) {
        typename Index::iterator it = index.find(key);
        if (it == index.end()) return std::shared_ptr<const V>();
        touch(it->second.get());
        return it->second->value;
    }
    void insert(
        const K& key, std::shared_ptr<const V> value, std::size_t capacity) {
        if (!capacity) return;
        std::unique_ptr<Node> node(new Node(key, std::move(value)));
        bool created = buckets.empty() || buckets.front().frequency != 1;
        if (created) buckets.emplace_front(1);
        typename Index::iterator inserted;
        try {
            std::pair<typename Index::iterator, bool> result =
                index.emplace(key, std::move(node));
            if (!result.second) {
                if (created) buckets.pop_front();
                return;
            }
            inserted = result.first;
        } catch (...) {
            if (created) buckets.pop_front();
            throw;
        }
        // 插入可能 rehash；之后才查找受害者。查找失败回滚新条目及新桶。
        typename Index::iterator victim = index.end();
        try {
            if (index.size() > capacity) {
                BucketIt first = buckets.begin();
                if (!first->head) ++first;
                victim = index.find(first->tail->key);
            }
        } catch (...) {
            index.erase(inserted);
            if (created) buckets.pop_front();
            throw;
        }
        link(inserted->second.get(), buckets.begin());
        if (victim != index.end()) {
            BucketIt b = victim->second->bucket;
            unlink(victim->second.get());
            index.erase(victim);
            if (!b->head) buckets.erase(b);
        }
    }
    bool erase(const K& key) {
        typename Index::iterator it = index.find(key);
        if (it == index.end()) return false;
        BucketIt b = it->second->bucket;
        unlink(it->second.get());
        index.erase(it);
        if (!b->head) buckets.erase(b);
        return true;
    }
    void clear() {
        index.clear();
        buckets.clear();
    }
};

template <typename K, typename V, typename H, typename E>
class UnlimitedPolicy {
    std::unordered_map<K, std::shared_ptr<const V>, H, E> index;

public:
    UnlimitedPolicy(H h, E e) : index(0, std::move(h), std::move(e)) {}
    std::size_t size() const { return index.size(); }
    std::size_t bucket_count() const { return 0; }
    std::shared_ptr<const V> find(const K& key) {
        typename decltype(index)::iterator it = index.find(key);
        return it == index.end() ? std::shared_ptr<const V>() : it->second;
    }
    void insert(const K& k, std::shared_ptr<const V> v, std::size_t) {
        index.emplace(k, std::move(v));
    }
    bool erase(const K& k) { return index.erase(k) != 0; }
    void clear() { index.clear(); }
};

// 以类型标签表达策略，保持工厂和包装层共用同一套实现。
struct LRU {
    static const bool unbounded = false;
    template <typename K, typename V, typename H, typename E>
    using Storage = OrderedPolicy<K, V, H, E, false>;
};
struct LFU {
    static const bool unbounded = false;
    template <typename K, typename V, typename H, typename E>
    using Storage = OrderedPolicy<K, V, H, E, true>;
};
struct Unlimited {
    static const bool unbounded = true;
    template <typename K, typename V, typename H, typename E>
    using Storage = UnlimitedPolicy<K, V, H, E>;
};
inline void increment(std::size_t& n) {
    if (n != std::numeric_limits<std::size_t>::max()) ++n;
}
}  // namespace cache_detail

/// 透明函数缓存：拥有 decay 后的 Callable；借用捕获的对象必须活到所有调用结束。
/// 仅支持可复制的非引用、非 void 返回值；不适用于输出参数或依赖副作用的函数。
/// 默认键要求参数可复制且可哈希；非拥有输入/不可复制参数需自定义拥有型键。
/// Key Extractor 在锁内接收移动前的 const 参数；不得修改参数或重入本缓存。
/// Hash/Equal 必须稳定、满足 unordered_map 契约；析构函数不得抛出。
///
/// 未命中在锁外调用 Callable，允许递归及重复并发计算。每个 miss 返回自身计算
/// 结果，最先提交的结果保留在缓存。缓存锁不保护 Callable 及其捕获对象。
/// clear 重置统计并阻止此前所有在途计算回填；erase 保留统计，且同样阻止此前
/// 所有键的在途计算回填（避免保留无限增长的逐键墓碑）。调用仍返回计算结果。
/// Key 生成/查询异常不计数；成功查询命中后计 hit，未命中计 miss（含业务异常）；
/// 后续复制/分配异常会传播，不缓存异常，已成功的访问顺序更新不回滚。
/// hits/misses 在 size_t 上限饱和；并发 miss 的提交检查不额外计 hit。
///
/// 禁止复制；移动转移整个稳定状态，不搬动内部迭代器。移动源仅可析构、赋值，
/// 其他操作抛 logic_error。移动/析构不得与操作并发；普通调用与管理接口可并发。
template <typename Callable, typename Signature, typename Policy,
    typename KeyExtractor = TupleKey, typename Hash = TupleHash,
    typename Equal = void>
class MemoizedFunction;

template <typename F, typename R, typename... A, typename P, typename X,
    typename H, typename E>
class MemoizedFunction<F, R(A...), P, X, H, E> {
    static_assert(!std::is_reference<R>::value && !std::is_void<R>::value &&
                      std::is_copy_constructible<R>::value,
        "cache requires a copyable non-reference, non-void result");
    typedef typename std::decay<decltype(std::declval<X&>()(std::declval<
        const typename std::remove_reference<A>::type&>()...))>::type K;
    static_assert(std::is_copy_constructible<K>::value,
        "cache key must be copyable; provide an owning key extractor");
    typedef typename std::conditional<std::is_void<E>::value, std::equal_to<K>,
        E>::type Eq;
    struct State {
        F func;
        X key;
        mutable std::mutex mutex;
        typename P::template Storage<K, R, H, Eq> storage;
        std::size_t capacity, hits, misses;
        std::shared_ptr<const char> generation;
        template <typename C>
        State(std::size_t cap, C&& f, X x, H h, Eq e)
            : func(std::forward<C>(f)),
              key(std::move(x)),
              storage(std::move(h), std::move(e)),
              capacity(cap),
              hits(0),
              misses(0),
              generation(std::make_shared<char>()) {}
    };
    std::unique_ptr<State> state;
    State& get() const {
        if (!state) throw std::logic_error("moved-from function cache");
        return *state;
    }

public:
    template <typename C>
    explicit MemoizedFunction(
        std::size_t capacity, C&& f, X x = X(), H h = H(), Eq e = Eq())
        : state(new State(
              P::unbounded ? std::numeric_limits<std::size_t>::max() : capacity,
              std::forward<C>(f), std::move(x), std::move(h), std::move(e))) {}
    MemoizedFunction(const MemoizedFunction&) = delete;
    MemoizedFunction& operator=(const MemoizedFunction&) = delete;
    MemoizedFunction(MemoizedFunction&&) noexcept = default;
    MemoizedFunction& operator=(MemoizedFunction&&) noexcept = default;

    R operator()(A... args) {
        State& s = get();
        std::unique_lock<std::mutex> lock(s.mutex);
        // 零容量也统计 miss，但完全跳过 Key/Hash/存储操作。
        if (!s.capacity) {
            cache_detail::increment(s.misses);
            lock.unlock();
            return s.func(std::forward<A>(args)...);
        }
        K key =
            s.key(static_cast<const typename std::remove_reference<A>::type&>(
                args)...);
        std::shared_ptr<const R> found = s.storage.find(key);
        if (found) {
            cache_detail::increment(s.hits);
            lock.unlock();
            return *found;
        }
        cache_detail::increment(s.misses);
        std::shared_ptr<const char> generation = s.generation;
        lock.unlock();
        R result = s.func(std::forward<A>(args)...);
        std::shared_ptr<const R> value = std::make_shared<R>(result);
        lock.lock();
        if (generation == s.generation && !s.storage.find(key))
            s.storage.insert(key, std::move(value), s.capacity);
        lock.unlock();
        return result;
    }
    CacheInfo cache_info() const {
        State& s = get();
        std::lock_guard<std::mutex> lock(s.mutex);
        return CacheInfo{s.hits, s.misses, s.storage.size(), s.capacity,
            P::unbounded, s.storage.bucket_count()};
    }
    void cache_clear() {
        State& s = get();
        std::shared_ptr<const char> next = std::make_shared<char>();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.storage.clear();
        s.hits = s.misses = 0;
        s.generation = std::move(next);
    }
    bool cache_erase(const typename std::remove_reference<A>::type&... args) {
        State& s = get();
        std::shared_ptr<const char> next = std::make_shared<char>();
        std::lock_guard<std::mutex> lock(s.mutex);
        bool erased = s.storage.erase(s.key(args...));
        s.generation = std::move(next);
        return erased;
    }
};

/// 旧显式类入口保留 std::function 所有权；推荐工厂直接保存具体 Callable。
template <typename R, typename... A>
using LRUCache =
    MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LRU>;
template <typename R, typename... A>
using LFUCache =
    MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LFU>;

/// 默认容量 128，容量 0 禁用缓存。make_cache 无淘汰元数据。
/// 例如 make_lru_cache(compute)、make_lfu_cache(256,
/// compute)、make_cache(compute)。 自定义键：make_lru_cache(128, compute,
/// extractor, hash, equal)，LFU 同形； make_cache(compute, extractor, hash,
/// equal) 无容量参数。 extractor 接收 const
/// 参数引用，返回可复制、拥有数据的键；hash/equal 作用于此键。
/// 重载/泛型函数对象可用 make_*<R, Args...> 降级；此旧入口保留 std::function
/// 返回类型和复制目标的要求。重载自由函数也可先 static_cast 为所需函数指针。
template <typename F, typename X = TupleKey, typename H = TupleHash>
MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, cache_detail::LRU, X, H>
make_lru_cache(std::size_t capacity, F&& f, X x = X(), H h = H()) {
    typedef MemoizedFunction<typename std::decay<F>::type,
        typename callable_signature<F>::type, cache_detail::LRU, X, H>
        Cache;
    return Cache(capacity, std::forward<F>(f), std::move(x), std::move(h));
}
template <typename F, typename X, typename H, typename E>
MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, cache_detail::LRU, X, H, E>
make_lru_cache(std::size_t capacity, F&& f, X x, H h, E e) {
    typedef MemoizedFunction<typename std::decay<F>::type,
        typename callable_signature<F>::type, cache_detail::LRU, X, H, E>
        Cache;
    return Cache(
        capacity, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
template <typename R, typename... A, typename F>
MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LRU>
make_lru_cache(std::size_t capacity, F&& f) {
    return MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LRU>(
        capacity, std::forward<F>(f));
}
template <typename F>
auto make_lru_cache(F&& f)
    -> decltype(make_lru_cache(128, std::forward<F>(f))) {
    return make_lru_cache(128, std::forward<F>(f));
}
template <typename R, typename... A, typename F>
auto make_lru_cache(F&& f)
    -> decltype(make_lru_cache<R, A...>(128, std::forward<F>(f))) {
    return make_lru_cache<R, A...>(128, std::forward<F>(f));
}
template <typename F, typename X = TupleKey, typename H = TupleHash>
MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, cache_detail::LFU, X, H>
make_lfu_cache(std::size_t capacity, F&& f, X x = X(), H h = H()) {
    typedef MemoizedFunction<typename std::decay<F>::type,
        typename callable_signature<F>::type, cache_detail::LFU, X, H>
        Cache;
    return Cache(capacity, std::forward<F>(f), std::move(x), std::move(h));
}
template <typename F, typename X, typename H, typename E>
MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, cache_detail::LFU, X, H, E>
make_lfu_cache(std::size_t capacity, F&& f, X x, H h, E e) {
    typedef MemoizedFunction<typename std::decay<F>::type,
        typename callable_signature<F>::type, cache_detail::LFU, X, H, E>
        Cache;
    return Cache(
        capacity, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
template <typename R, typename... A, typename F>
MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LFU>
make_lfu_cache(std::size_t capacity, F&& f) {
    return MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LFU>(
        capacity, std::forward<F>(f));
}
template <typename F>
auto make_lfu_cache(F&& f)
    -> decltype(make_lfu_cache(128, std::forward<F>(f))) {
    return make_lfu_cache(128, std::forward<F>(f));
}
template <typename R, typename... A, typename F>
auto make_lfu_cache(F&& f)
    -> decltype(make_lfu_cache<R, A...>(128, std::forward<F>(f))) {
    return make_lfu_cache<R, A...>(128, std::forward<F>(f));
}
template <typename F, typename X = TupleKey, typename H = TupleHash>
MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, cache_detail::Unlimited, X, H>
make_cache(F&& f, X x = X(), H h = H()) {
    typedef MemoizedFunction<typename std::decay<F>::type,
        typename callable_signature<F>::type, cache_detail::Unlimited, X, H>
        Cache;
    return Cache(std::numeric_limits<std::size_t>::max(), std::forward<F>(f),
        std::move(x), std::move(h));
}
template <typename F, typename X, typename H, typename E>
MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, cache_detail::Unlimited, X, H, E>
make_cache(F&& f, X x, H h, E e) {
    typedef MemoizedFunction<typename std::decay<F>::type,
        typename callable_signature<F>::type, cache_detail::Unlimited, X, H, E>
        Cache;
    return Cache(std::numeric_limits<std::size_t>::max(), std::forward<F>(f),
        std::move(x), std::move(h), std::move(e));
}
template <typename R, typename... A, typename F>
MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::Unlimited>
make_cache(F&& f) {
    return MemoizedFunction<std::function<R(A...)>, R(A...),
        cache_detail::Unlimited>(
        std::numeric_limits<std::size_t>::max(), std::forward<F>(f));
}
// 重载自由函数无法推导 F；显式参数列表先确定函数指针类型以选择重载。
template <typename R, typename... A>
MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LRU>
make_lru_cache(
    std::size_t capacity, typename std::add_pointer<R(A...)>::type f) {
    return MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LRU>(
        capacity, f);
}
template <typename R, typename... A>
auto make_lru_cache(typename std::add_pointer<R(A...)>::type f)
    -> decltype(make_lru_cache<R, A...>(128, f)) {
    return make_lru_cache<R, A...>(128, f);
}
template <typename R, typename... A>
MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LFU>
make_lfu_cache(
    std::size_t capacity, typename std::add_pointer<R(A...)>::type f) {
    return MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::LFU>(
        capacity, f);
}
template <typename R, typename... A>
auto make_lfu_cache(typename std::add_pointer<R(A...)>::type f)
    -> decltype(make_lfu_cache<R, A...>(128, f)) {
    return make_lfu_cache<R, A...>(128, f);
}
template <typename R, typename... A>
MemoizedFunction<std::function<R(A...)>, R(A...), cache_detail::Unlimited>
make_cache(typename std::add_pointer<R(A...)>::type f) {
    return MemoizedFunction<std::function<R(A...)>, R(A...),
        cache_detail::Unlimited>(std::numeric_limits<std::size_t>::max(), f);
}
}  // namespace mental1104
#endif  // MENTAL1104_CORE_CACHE_H
