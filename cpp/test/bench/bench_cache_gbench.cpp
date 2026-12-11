#include <benchmark/benchmark.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

#include "mental1104/core/cache.h"
#if defined(__unix__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

namespace {
// 每轮一次函数调用。rounds=0 测轻量开销，128 测较重纯计算；输入完全确定。
std::uint64_t workload(std::uint64_t key, int rounds) {
    for (int i = 0; i < rounds; ++i) key = key * 6364136223846793005ULL + 1;
    return key;
}

// 重构前 LRU 算法的单参数快照（原 tuple key、std::function、链表及
// operator[]）。 仅用在单线程正容量基准，不把旧代码的不安全并发当作可比实现。
class LegacyLRU {
    typedef std::tuple<std::uint64_t> Key;
    typedef std::list<std::pair<Key, std::uint64_t>> List;
    std::unordered_map<Key, List::iterator, mental1104::TupleHash> index;
    List order;
    std::function<std::uint64_t(std::uint64_t)> func;

public:
    explicit LegacyLRU(std::function<std::uint64_t(std::uint64_t)> f)
        : func(f) {}
    std::uint64_t operator()(std::uint64_t n) {
        Key key(n);
        auto found = index.find(key);
        if (found != index.end()) {
            order.splice(order.begin(), order, found->second);
            return found->second->second;
        }
        auto value = func(n);
        order.emplace_front(key, value);
        index[key] = order.begin();
        if (index.size() > 128) {
            index.erase(order.back().first);
            order.pop_back();
        }
        return value;
    }
};

struct Usage {
    double user = 0, sys = 0, rss = 0;
    long voluntary = 0, involuntary = 0;
};
Usage usage() {
    Usage result;
#if defined(__unix__) || defined(__APPLE__)
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    result.user = u.ru_utime.tv_sec + u.ru_utime.tv_usec / 1e6;
    result.sys = u.ru_stime.tv_sec + u.ru_stime.tv_usec / 1e6;
    result.rss = static_cast<double>(u.ru_maxrss);
#if defined(__APPLE__)
    result.rss /= 1024;
#endif
    result.voluntary = u.ru_nvcsw;
    result.involuntary = u.ru_nivcsw;
#endif
    return result;
}

// 吞吐与逐调用读钟分开。资源为进程差值；RSS 为进程累计峰值（KiB）。
// 多线程时只由线程 0 写资源/延迟计数，延迟样本期间其他线程同样执行采样。
// 框架输出各 trial、mean/stddev/cv；采样延迟包含读钟开销和系统调度噪声。
template <typename Cache>
void measure(benchmark::State& state, Cache& cache, int hit_percent) {
    for (std::uint64_t i = 0; i < 64; ++i) benchmark::DoNotOptimize(cache(i));
    std::uint64_t iteration = 0;
    auto key = [&]() -> std::uint64_t {
        std::uint64_t n = iteration++;
        return n % 100 < static_cast<std::uint64_t>(hit_percent) ? n % 64
                                                                 : 1000 + n;
    };
    Usage before = usage();
    auto start = std::chrono::steady_clock::now();
    for (auto _ : state) benchmark::DoNotOptimize(cache(key()));
    auto end = std::chrono::steady_clock::now();
    Usage after = usage();
    state.counters["ops_per_second"] = benchmark::Counter(
        static_cast<double>(state.iterations()), benchmark::Counter::kIsRate);
    std::vector<double> latency;
    for (int i = 0; i < 1024; ++i) {
        auto a = std::chrono::steady_clock::now();
        benchmark::DoNotOptimize(cache(key()));
        latency.push_back(std::chrono::duration<double, std::nano>(
            std::chrono::steady_clock::now() - a)
                .count());
    }
    if (state.thread_index() != 0) return;
    std::sort(latency.begin(), latency.end());
    state.counters["p50_ns"] = latency[511];
    state.counters["p95_ns"] = latency[972];
    state.counters["p99_ns"] = latency[1013];
    state.counters["max_ns"] = latency.back();
#if defined(__unix__) || defined(__APPLE__)
    state.counters["user_s"] = after.user - before.user;
    state.counters["sys_s"] = after.sys - before.sys;
    state.counters["cpu_pct"] =
        100 * (after.user - before.user + after.sys - before.sys) /
        std::chrono::duration<double>(end - start).count();
    state.counters["rss_peak_kib"] = after.rss;
    state.counters["ctx_voluntary"] =
        static_cast<double>(after.voluntary - before.voluntary);
    state.counters["ctx_involuntary"] =
        static_cast<double>(after.involuntary - before.involuntary);
#else
    (void)before;
    (void)after;
    (void)start;
    (void)end;
#endif
}

void BM_Direct(benchmark::State& state) {
    auto direct = [&](std::uint64_t n) {
        return workload(n, static_cast<int>(state.range(1)));
    };
    measure(state, direct, static_cast<int>(state.range(0)));
}
void BM_LegacyLRU(benchmark::State& state) {
    LegacyLRU cache([&](std::uint64_t n) {
        return workload(n, static_cast<int>(state.range(1)));
    });
    measure(state, cache, static_cast<int>(state.range(0)));
}
void BM_LRU(benchmark::State& state) {
    auto cache = mental1104::make_lru_cache([&](std::uint64_t n) {
        return workload(n, static_cast<int>(state.range(1)));
    });
    measure(state, cache, static_cast<int>(state.range(0)));
}
void BM_LFU(benchmark::State& state) {
    auto cache = mental1104::make_lfu_cache([&](std::uint64_t n) {
        return workload(n, static_cast<int>(state.range(1)));
    });
    measure(state, cache, static_cast<int>(state.range(0)));
}
void BM_Unlimited(benchmark::State& state) {
    auto cache =
        mental1104::make_cache([](std::uint64_t n) { return workload(n, 0); });
    measure(state, cache, 100);  // 避免无限 miss 基准随自动迭代次数耗尽内存。
}

// 各 trial/线程共享同一缓存，实际争用同一把锁；不把每线程私有缓存当作争用。
template <typename P>
void BM_Contended(benchmark::State& state) {
    typedef mental1104::MemoizedFunction<
        std::function<std::uint64_t(std::uint64_t)>,
        std::uint64_t(std::uint64_t), P>
        Cache;
    static Cache shared(128, [](std::uint64_t n) { return workload(n, 0); });
    measure(state, shared, 100);
}
void arguments(benchmark::internal::Benchmark* b) {
    for (int rate : {0, 50, 90, 100})
        for (int rounds : {0, 128}) b->Args({rate, rounds});
    b->UseRealTime()->MinTime(0.05)->MinWarmUpTime(0.01)->Repetitions(5);
}
BENCHMARK(BM_Direct)->Apply(arguments);
BENCHMARK(BM_LegacyLRU)->Apply(arguments);
BENCHMARK(BM_LRU)->Apply(arguments);
BENCHMARK(BM_LFU)->Apply(arguments);
BENCHMARK(BM_Unlimited)
    ->UseRealTime()
    ->MinTime(0.05)
    ->MinWarmUpTime(0.01)
    ->Repetitions(5);
BENCHMARK_TEMPLATE(BM_Contended, mental1104::cache_detail::LRU)
    ->UseRealTime()
    ->Threads(1)
    ->Threads(4)
    ->MinTime(0.05)
    ->MinWarmUpTime(0.01)
    ->Repetitions(5);
BENCHMARK_TEMPLATE(BM_Contended, mental1104::cache_detail::LFU)
    ->UseRealTime()
    ->Threads(1)
    ->Threads(4)
    ->MinTime(0.05)
    ->MinWarmUpTime(0.01)
    ->Repetitions(5);
}  // namespace
BENCHMARK_MAIN();
