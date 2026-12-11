#include <cstdlib>
#include <new>

#include "mental1104/core/cache.h"

namespace {
// 本程序独立于测试框架；精确枚举缓存操作中的每个分配失败位置。
int allocation_countdown = -1;
int hash_countdown = -1;
int key_countdown = -1;
int equal_countdown = -1;
void fault(int& countdown) {
    if (countdown == 0) throw std::bad_alloc();
    if (countdown > 0) --countdown;
}
struct Key {
    int value;
    explicit Key(int n) : value(n) {}
    Key(const Key& other) : value(other.value) { fault(key_countdown); }
};
struct Extract {
    Key operator()(int n) const { return Key(n); }
};
struct Hash {
    std::size_t operator()(const Key&) const {
        fault(hash_countdown);
        return 0;  // 强制碰撞以测试 Equal 的所有阶段。
    }
};
struct Equal {
    bool operator()(const Key& a, const Key& b) const {
        fault(equal_countdown);
        return a.value == b.value;
    }
};
void disable_faults() {
    allocation_countdown = hash_countdown = key_countdown = equal_countdown =
        -1;
}

template <typename Policy>
bool check_policy() {
    typedef mental1104::cache_detail::MemoizedFunction<std::function<int(int)>,
        int(int), Policy, Extract, Hash, Equal>
        Cache;
    // 包括 miss、命中频率更新、删除、清理四条路径。
    for (int kind = 0; kind < 4; ++kind) {
        int failed = 0;
        for (int point = 0; point < 30; ++point) {
            for (int operation = 0; operation < 4; ++operation) {
                Cache cache(2, [](int n) { return n * 2; });
                cache(1);
                cache(2);
                int* countdown[] = {&allocation_countdown, &hash_countdown,
                    &key_countdown, &equal_countdown};
                *countdown[kind] = point;
                bool threw = false;
                try {
                    if (operation == 0) (void)cache(3);
                    if (operation == 1) (void)cache(1);
                    if (operation == 2) (void)cache.cache_erase(1);
                    if (operation == 3) cache.cache_clear();
                } catch (const std::bad_alloc&) {
                    ++failed;
                    threw = true;
                }
                disable_faults();
                if (threw) {
                    // 失败的插入/访问/删除/清理不能提前淘汰原有两个条目。
                    const auto before_probe = cache.cache_info();
                    if (before_probe.currsize != 2 || cache(1) != 2 ||
                        cache(2) != 4 ||
                        cache.cache_info().misses != before_probe.misses)
                        return false;
                }
                if (!Policy::unbounded && cache.cache_info().currsize > 2)
                    return false;
                if (cache.cache_info().policy_buckets >
                    cache.cache_info().currsize)
                    return false;
                // 异常后仍可查找、淘汰、删除和复用，防止悬空链节点残留。
                for (int n = 0; n < 10; ++n) {
                    if (cache(n) != n * 2 || cache(n) != n * 2) return false;
                    if (!cache.cache_erase(n)) return false;
                }
                cache.cache_clear();
                if (cache.cache_info().currsize != 0 || cache(42) != 84)
                    return false;
            }
        }
        if (!failed) return false;
    }
    return true;
}
}  // namespace

void* operator new(std::size_t size) {
    fault(allocation_countdown);
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
#if M1104_HAS_CXX14
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
#endif

int main() {
    return check_policy<mental1104::cache_detail::LRU>() &&
                   check_policy<mental1104::cache_detail::LFU>() &&
                   check_policy<mental1104::cache_detail::Unlimited>()
               ? 0
               : 1;
}
