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
#include <variant>

#include "mental1104/foundation/std/callable_traits.h"

namespace mental1104 {
/// maxsize == size_t 最大值且 unbounded == true 表示无限容量。
struct CacheInfo {
    std::size_t hits, misses, currsize, maxsize;
    bool unbounded;
    // 策略诊断：无限缓存为 0，有限缓存不超过 currsize。
    std::size_t policy_buckets;
};

namespace cache_detail {
/// 以实际 const 调用表达式诊断哈希，不要求调用方重复配置可推导的 Hash。
template <typename H, typename K, typename = void>
struct IsHashable : std::false_type {};
template <typename H, typename K>
struct IsHashable<H, K,
    std::void_t<decltype(std::declval<const H&>()(std::declval<const K&>()))>>
    : std::is_convertible<decltype(std::declval<const H&>()(
                              std::declval<const K&>())),
          std::size_t> {};

template <typename Tuple, std::size_t N>
struct TupleHashable
    : std::integral_constant<bool,
          IsHashable<std::hash<typename std::tuple_element<N - 1, Tuple>::type>,
              typename std::tuple_element<N - 1, Tuple>::type>::value &&
              TupleHashable<Tuple, N - 1>::value> {};
template <typename Tuple>
struct TupleHashable<Tuple, 0> : std::true_type {};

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

/// 元组哈希只供缓存内部使用，不向 std 注入 tuple 特化。
struct TupleHash {
    template <typename... T>
    typename std::enable_if<
        TupleHashable<std::tuple<T...>, sizeof...(T)>::value, std::size_t>::type
    operator()(const std::tuple<T...>& key) const {
        std::size_t seed = 0;
        TupleHasher<std::tuple<T...>, sizeof...(T)>::append(seed, key);
        return seed;
    }
};

/// 默认键复制参数的 decay 类型；裸指针、reference_wrapper、非拥有视图
/// 不复制所指内容，这类输入应显式提供拥有数据的 Key Extractor。
struct TupleKey {
    template <typename... T>
    std::tuple<typename std::decay<T>::type...> operator()(
        const T&... args) const {
        return std::tuple<typename std::decay<T>::type...>(args...);
    }
};
struct DefaultHash {};
struct DefaultEqual {};
template <typename K>
struct HashFor {
    typedef std::hash<K> type;
};
template <typename... T>
struct HashFor<std::tuple<T...>> {
    typedef TupleHash type;
};
template <typename K>
typename HashFor<K>::type select_hash(DefaultHash) {
    return typename HashFor<K>::type();
}
template <typename K, typename H>
H select_hash(H hash) {
    return hash;
}
template <typename K>
std::equal_to<K> select_equal(DefaultEqual) {
    return std::equal_to<K>();
}
template <typename K, typename E>
E select_equal(E equal) {
    return equal;
}

template <typename F>
void validate_callable(const F&) {}
template <typename R, typename... A>
void validate_callable(R (*function)(A...)) {
    if (!function)
        throw std::invalid_argument(
            "cache callable is a null function pointer");
}
template <typename R, typename... A>
void validate_callable(R (*function)(A...) noexcept) {
    if (!function)
        throw std::invalid_argument(
            "cache callable is a null function pointer");
}
template <typename R, typename... A>
void validate_callable(const std::function<R(A...)>& function) {
    if (!function)
        throw std::invalid_argument("cache callable is an empty std::function");
}

/// 每次操作局部持有移出的 Value；必须先于锁声明，异常展开时也在解锁后释放。
/// 单条淘汰/删除不分配；clear 先分配完整的暂存区，失败时保留原缓存和统计。
template <typename V>
struct RetiredValues {
    std::shared_ptr<const V> single;
    // MSVC 调试版 vector 默认构造会在 noexcept 内分配迭代器代理。
    // 仅清空时按已知大小分配数组，分配异常可由调用者正常捕获。
    std::unique_ptr<std::shared_ptr<const V>[]> cleared;
    void prepare_clear(std::size_t size) {
        if (size) cleared.reset(new std::shared_ptr<const V>[size]);
    }
};

/// MSVC 按迭代器删除时也可能重新计算哈希。先计算再入表，确保回滚、淘汰
/// 和删除不在修改链表后调用可能抛出异常的用户哈希。查询借用键，表内持有副本。
template <typename K, typename T, typename H, typename E>
class CacheIndex {
    struct Key {
        std::size_t hash;
        std::variant<K, const K*> data;
        const K& get() const {
            return data.index() == 0 ? std::get<0>(data) : *std::get<1>(data);
        }
    };
    struct Hash {
        std::size_t operator()(const Key& key) const noexcept {
            return key.hash;
        }
    };
    struct Equal {
        E equal;
        bool operator()(const Key& a, const Key& b) const {
            return equal(a.get(), b.get());
        }
    };
    H hash;
    std::unordered_map<Key, T, Hash, Equal> entries;

public:
    typedef typename decltype(entries)::iterator iterator;
    CacheIndex(H h, E e)
        : hash(std::move(h)), entries(0, Hash{}, Equal{std::move(e)}) {}
    std::size_t size() const { return entries.size(); }
    iterator begin() { return entries.begin(); }
    iterator end() { return entries.end(); }
    iterator find(const K& key) {
        return entries.find(
            Key{static_cast<std::size_t>(hash(key)), std::addressof(key)});
    }
    std::pair<iterator, bool> emplace(const K& key, T value) {
        return entries.emplace(
            Key{static_cast<std::size_t>(hash(key)), key}, std::move(value));
    }
    void erase(iterator it) { entries.erase(it); }
    void clear() { entries.clear(); }
};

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
    typedef CacheIndex<K, std::unique_ptr<Node>, H, E> Index;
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
    typedef RetiredValues<V> Retired;
    OrderedPolicy(H h, E e) : index(std::move(h), std::move(e)) {}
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
    void insert(const K& key, const std::shared_ptr<const V>& value,
        std::size_t capacity, Retired& retired) {
        if (!capacity) return;
        std::unique_ptr<Node> node(new Node(key, value));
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
            retired.single = std::move(inserted->second->value);
            index.erase(inserted);
            if (created) buckets.pop_front();
            throw;
        }
        link(inserted->second.get(), buckets.begin());
        if (victim != index.end()) {
            BucketIt b = victim->second->bucket;
            unlink(victim->second.get());
            retired.single = std::move(victim->second->value);
            index.erase(victim);
            if (!b->head) buckets.erase(b);
        }
    }
    bool erase(const K& key, Retired& retired) {
        typename Index::iterator it = index.find(key);
        if (it == index.end()) return false;
        BucketIt b = it->second->bucket;
        unlink(it->second.get());
        retired.single = std::move(it->second->value);
        index.erase(it);
        if (!b->head) buckets.erase(b);
        return true;
    }
    void clear(Retired& retired) {
        retired.prepare_clear(index.size());
        std::size_t next = 0;
        for (auto& entry : index)
            retired.cleared[next++] = std::move(entry.second->value);
        index.clear();
        buckets.clear();
    }
};

template <typename K, typename V, typename H, typename E>
class UnlimitedPolicy {
    CacheIndex<K, std::shared_ptr<const V>, H, E> index;

public:
    typedef RetiredValues<V> Retired;
    UnlimitedPolicy(H h, E e) : index(std::move(h), std::move(e)) {}
    std::size_t size() const { return index.size(); }
    std::size_t bucket_count() const { return 0; }
    std::shared_ptr<const V> find(const K& key) {
        typename decltype(index)::iterator it = index.find(key);
        return it == index.end() ? std::shared_ptr<const V>() : it->second;
    }
    void insert(
        const K& k, const std::shared_ptr<const V>& v, std::size_t, Retired&) {
        index.emplace(k, v);
    }
    bool erase(const K& k, Retired& retired) {
        auto it = index.find(k);
        if (it == index.end()) return false;
        retired.single = std::move(it->second);
        index.erase(it);
        return true;
    }
    void clear(Retired& retired) {
        retired.prepare_clear(index.size());
        std::size_t next = 0;
        for (auto& entry : index)
            retired.cleared[next++] = std::move(entry.second);
        index.clear();
    }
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

/// 透明函数缓存：拥有 decay 后的 Callable；借用捕获的对象必须活到所有调用结束。
/// 仅支持可复制的非引用、非 void 返回值；不适用于输出参数或依赖副作用的函数。
/// 默认键要求参数可复制且可哈希；非拥有输入/不可复制参数需自定义拥有型键。
/// Key Extractor 在锁内接收移动前的 const 参数；不得修改参数或重入本缓存。
/// Value 最终释放在锁外，可重入仍存活的缓存；缓存本身析构期间不得重入。
/// Key 的生成、复制、析构及 Hash/Equal 仍可能在锁内执行，均不得重入本缓存；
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
    typename KeyExtractor = TupleKey, typename Hash = DefaultHash,
    typename Equal = DefaultEqual>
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
    typedef typename std::conditional<std::is_same<H, DefaultHash>::value,
        typename HashFor<K>::type, H>::type Hasher;
    typedef typename std::conditional<std::is_same<E, DefaultEqual>::value,
        std::equal_to<K>, E>::type Eq;
    static_assert(IsHashable<Hasher, K>::value,
        "cache key is not hashable; provide a Hash callable returning size_t");
    typedef typename P::template Storage<K, R, Hasher, Eq> Storage;
    struct State {
        F func;
        X key;
        mutable std::mutex mutex;
        Storage storage;
        std::size_t capacity, hits, misses;
        std::shared_ptr<const char> generation;
        template <typename C>
        State(std::size_t cap, C&& f, X x, H h, E e)
            : func(std::forward<C>(f)),
              key(std::move(x)),
              storage(
                  select_hash<K>(std::move(h)), select_equal<K>(std::move(e))),
              capacity(cap),
              hits(0),
              misses(0),
              generation(std::make_shared<char>()) {
            validate_callable(func);
        }
    };
    std::unique_ptr<State> state;
    State& get() const {
        if (!state) throw std::logic_error("moved-from function cache");
        return *state;
    }

public:
    template <typename C>
    explicit MemoizedFunction(
        std::size_t capacity, C&& f, X x = X(), H h = H(), E e = E())
        : state(new State(
              P::unbounded ? std::numeric_limits<std::size_t>::max() : capacity,
              std::forward<C>(f), std::move(x), std::move(h), std::move(e))) {}
    MemoizedFunction(const MemoizedFunction&) = delete;
    MemoizedFunction& operator=(const MemoizedFunction&) = delete;
    MemoizedFunction(MemoizedFunction&&) noexcept = default;
    MemoizedFunction& operator=(MemoizedFunction&&) noexcept = default;

    R operator()(A... args) {
        State& s = get();
        typename Storage::Retired retired;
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
        {
            // 此锁晚于 result/value 构造；异常展开先解锁，再释放候选结果。
            std::lock_guard<std::mutex> commit(s.mutex);
            if (generation == s.generation && !s.storage.find(key))
                s.storage.insert(key, value, s.capacity, retired);
        }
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
        typename Storage::Retired retired;
        std::lock_guard<std::mutex> lock(s.mutex);
        s.storage.clear(retired);
        s.hits = s.misses = 0;
        s.generation = std::move(next);
    }
    bool cache_erase(const typename std::remove_reference<A>::type&... args) {
        State& s = get();
        std::shared_ptr<const char> next = std::make_shared<char>();
        typename Storage::Retired retired;
        std::lock_guard<std::mutex> lock(s.mutex);
        bool erased = s.storage.erase(s.key(args...), retired);
        s.generation = std::move(next);
        return erased;
    }
};

// 工厂只共用返回类型与构造步骤，不引入签名降级或类型擦除分支。
template <typename P, typename F, typename X, typename H, typename E>
using FunctionCache = MemoizedFunction<typename std::decay<F>::type,
    typename callable_signature<F>::type, P, X, H, E>;
template <typename P, typename F, typename X, typename H, typename E>
FunctionCache<P, F, X, H, E> make_function_cache(
    std::size_t capacity, F&& f, X x, H h, E e) {
    return FunctionCache<P, F, X, H, E>(
        capacity, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
}  // namespace cache_detail

template <typename F, typename X = cache_detail::TupleKey,
    typename H = cache_detail::DefaultHash,
    typename E = cache_detail::DefaultEqual>
cache_detail::FunctionCache<cache_detail::LRU, F, X, H, E> make_lru_cache(
    std::size_t capacity, F&& f, X x = X(), H h = H(), E e = E()) {
    return cache_detail::make_function_cache<cache_detail::LRU>(
        capacity, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
template <typename F, typename X = cache_detail::TupleKey,
    typename H = cache_detail::DefaultHash,
    typename E = cache_detail::DefaultEqual>
cache_detail::FunctionCache<cache_detail::LRU, F, X, H, E> make_lru_cache(
    F&& f, X x = X(), H h = H(), E e = E()) {
    return cache_detail::make_function_cache<cache_detail::LRU>(
        128, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
template <typename F, typename X = cache_detail::TupleKey,
    typename H = cache_detail::DefaultHash,
    typename E = cache_detail::DefaultEqual>
cache_detail::FunctionCache<cache_detail::LFU, F, X, H, E> make_lfu_cache(
    std::size_t capacity, F&& f, X x = X(), H h = H(), E e = E()) {
    return cache_detail::make_function_cache<cache_detail::LFU>(
        capacity, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
template <typename F, typename X = cache_detail::TupleKey,
    typename H = cache_detail::DefaultHash,
    typename E = cache_detail::DefaultEqual>
cache_detail::FunctionCache<cache_detail::LFU, F, X, H, E> make_lfu_cache(
    F&& f, X x = X(), H h = H(), E e = E()) {
    return cache_detail::make_function_cache<cache_detail::LFU>(
        128, std::forward<F>(f), std::move(x), std::move(h), std::move(e));
}
template <typename F, typename X = cache_detail::TupleKey,
    typename H = cache_detail::DefaultHash,
    typename E = cache_detail::DefaultEqual>
cache_detail::FunctionCache<cache_detail::Unlimited, F, X, H, E> make_cache(
    F&& f, X x = X(), H h = H(), E e = E()) {
    return cache_detail::make_function_cache<cache_detail::Unlimited>(
        std::numeric_limits<std::size_t>::max(), std::forward<F>(f),
        std::move(x), std::move(h), std::move(e));
}
}  // namespace mental1104
#endif  // MENTAL1104_CORE_CACHE_H
