#include <benchmark/benchmark.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <mutex>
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

// 仅在计时循环外同步阶段，禁止其他线程的预热/采样污染共享缓存统计差值。
class PhaseBarrier {
    std::mutex mutex;
    std::condition_variable changed;
    int arrived = 0;
    std::size_t generation = 0;

public:
    void wait(int participants) {
        std::unique_lock<std::mutex> lock(mutex);
        const std::size_t current = generation;
        if (++arrived == participants) {
            arrived = 0;
            ++generation;
            changed.notify_all();
        } else
            changed.wait(lock, [&] { return generation != current; });
    }
};
struct CacheSample {
    bool available = false;
    std::size_t hits = 0, misses = 0;
};
template <typename Cache>
auto sample_cache(const Cache& cache, int)
    -> decltype(cache.cache_info(), CacheSample()) {
    const auto info = cache.cache_info();
    CacheSample sample;
    sample.available = true;
    sample.hits = info.hits;
    sample.misses = info.misses;
    return sample;
}
// 直接调用没有缓存命中率，不把它伪装为 0% 命中。
template <typename Callable>
CacheSample sample_cache(const Callable&, long) {
    return CacheSample();
}

// 吞吐与逐调用读钟分开。资源为进程差值；RSS 为进程累计峰值（KiB）。
// 多线程时只由线程 0 写资源/延迟计数，延迟样本期间其他线程同样执行采样。
// 框架输出各 trial、mean/stddev/cv；采样延迟包含读钟开销和系统调度噪声。
template <typename Cache>
void measure(benchmark::State& state, Cache& cache, int hot_request_percent,
    PhaseBarrier* phase = NULL) {
    for (std::uint64_t i = 0; i < 64; ++i) benchmark::DoNotOptimize(cache(i));
    std::uint64_t iteration = 0;
    auto key = [&]() -> std::uint64_t {
        std::uint64_t n = iteration++;
        return n % 100 < static_cast<std::uint64_t>(hot_request_percent)
                   ? n % 64
                   : 1000 + n;
    };
    if (phase) phase->wait(state.threads());
    CacheSample cache_before;
    if (state.thread_index() == 0) cache_before = sample_cache(cache, 0);
    if (phase) phase->wait(state.threads());
    Usage before = usage();
    auto start = std::chrono::steady_clock::now();
    for (auto _ : state) benchmark::DoNotOptimize(cache(key()));
    auto end = std::chrono::steady_clock::now();
    Usage after = usage();
    if (phase) phase->wait(state.threads());
    CacheSample cache_after;
    if (state.thread_index() == 0) cache_after = sample_cache(cache, 0);
    // 起止统计由线程 0 读取，所有线程等待快照完成后才进入额外延迟采样。
    if (phase) phase->wait(state.threads());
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
    state.counters["hot_request_pct"] = hot_request_percent;
    if (cache_before.available && cache_after.available) {
        const std::size_t hits = cache_after.hits - cache_before.hits;
        const std::size_t misses = cache_after.misses - cache_before.misses;
        const std::size_t calls = hits + misses;
        // 只由线程 0 输出共享差值，避免框架合并计数器时重复统计。
        state.counters["measured_hits"] = static_cast<double>(hits);
        state.counters["measured_misses"] = static_cast<double>(misses);
        state.counters["hit_rate_pct"] = calls ? 100.0 * hits / calls : 0;
        if (calls !=
            static_cast<std::size_t>(state.iterations()) * state.threads())
            state.SkipWithError(
                "cache statistics include work outside throughput phase");
    }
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
struct LightWorkload {
    std::uint64_t operator()(std::uint64_t n) const { return workload(n, 0); }
};
template <typename P>
void BM_Contended(benchmark::State& state) {
    typedef mental1104::cache_detail::MemoizedFunction<LightWorkload,
        std::uint64_t(std::uint64_t), P>
        Cache;
    static Cache shared(128, LightWorkload());
    static PhaseBarrier phase;
    measure(state, shared, static_cast<int>(state.range(0)), &phase);
}
void arguments(benchmark::internal::Benchmark* b) {
    // 第一个参数为热点请求比例，不承诺与实际命中率相等。
    for (int hot_request_percent : {0, 50, 90, 100})
        for (int rounds : {0, 128}) b->Args({hot_request_percent, rounds});
    b->UseRealTime()->MinTime(0.05)->MinWarmUpTime(0.01)->Repetitions(5);
}
BENCHMARK(BM_Direct)->Apply(arguments);
BENCHMARK(BM_LRU)->Apply(arguments);
BENCHMARK(BM_LFU)->Apply(arguments);
BENCHMARK(BM_Unlimited)
    ->UseRealTime()
    ->MinTime(0.05)
    ->MinWarmUpTime(0.01)
    ->Repetitions(5);
BENCHMARK_TEMPLATE(BM_Contended, mental1104::cache_detail::LRU)
    ->Arg(50)
    ->Arg(100)
    ->UseRealTime()
    ->Threads(1)
    ->Threads(4)
    ->MinTime(0.05)
    ->MinWarmUpTime(0.01)
    ->Repetitions(5);
BENCHMARK_TEMPLATE(BM_Contended, mental1104::cache_detail::LFU)
    ->Arg(50)
    ->Arg(100)
    ->UseRealTime()
    ->Threads(1)
    ->Threads(4)
    ->MinTime(0.05)
    ->MinWarmUpTime(0.01)
    ->Repetitions(5);
}  // namespace
BENCHMARK_MAIN();
