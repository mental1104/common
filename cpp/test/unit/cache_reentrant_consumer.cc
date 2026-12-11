#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "mental1104/core/cache.h"

namespace {
struct ThrowHash {
    int* countdown;
    std::size_t operator()(int key) const {
        if (*countdown == 0) throw std::runtime_error("injected hash failure");
        if (*countdown > 0) --*countdown;
        return std::hash<int>()(key);
    }
};

// 析构回调既读取统计又调用缓存；失败时由 main 的看门线程终止，不能无限挂住。
template <typename Policy>
bool exercise_reentry() {
    for (int operation = 0; operation < 4; ++operation) {
        if (operation == 0 && Policy::unbounded) continue;
        for (int failure = 0; failure < (operation == 3 ? 12 : 1); ++failure) {
            int hash_countdown = -1, callbacks = 0;
            bool armed = false;
            const int target = operation == 3 ? 2 : 1;
            std::function<void(int)> released;
            auto function = [&](int n) {
                std::shared_ptr<int> value(new int(n), [&, n](int* p) {
                    delete p;
                    if (armed && n == target) {
                        armed = false;
                        hash_countdown = -1;
                        ++callbacks;
                        released(n);
                    }
                });
                // 只在 miss
                // 已进入业务函数后注入，覆盖提交查询、插入及淘汰回滚。
                if (operation == 3 && n == 2) hash_countdown = failure;
                return value;
            };
            auto extract = [](int n) { return n; };
            typedef mental1104::cache_detail::MemoizedFunction<
                decltype(function), std::shared_ptr<int>(int), Policy,
                decltype(extract), ThrowHash>
                Cache;
            Cache cache(
                1, std::move(function), extract, ThrowHash{&hash_countdown});
            bool observed_consistent_state = false;
            released = [&](int) {
                auto info = cache.cache_info();
                observed_consistent_state =
                    info.policy_buckets <= info.currsize;
                if (*cache(99) != 99) observed_consistent_state = false;
            };
            (void)cache(1);
            armed = true;
            if (operation == 0) (void)cache(2);  // LRU/LFU 淘汰。
            if (operation == 1 && !cache.cache_erase(1)) return false;
            if (operation == 2) cache.cache_clear();
            if (operation == 3) {
                try {
                    (void)cache(2);
                } catch (const std::runtime_error&) {
                }
                hash_countdown = -1;
                // 成功提交的候选结果在 clear 时释放；异常候选在展开时释放。
                cache.cache_clear();
            }
            armed = false;  // 缓存本身析构期间不允许回调重入。
            if (callbacks != 1 || !observed_consistent_state) return false;
            if (*cache(99) != 99) return false;
        }
    }
    return true;
}
}  // namespace

int main() {
    std::mutex mutex;
    std::condition_variable changed;
    bool finished = false;
    std::thread watchdog([&] {
        std::unique_lock<std::mutex> lock(mutex);
        if (!changed.wait_for(
                lock, std::chrono::seconds(10), [&] { return finished; })) {
            std::fputs("cache destructor reentry timed out\n", stderr);
            std::_Exit(88);
        }
    });
    bool passed = exercise_reentry<mental1104::cache_detail::LRU>() &&
                  exercise_reentry<mental1104::cache_detail::LFU>() &&
                  exercise_reentry<mental1104::cache_detail::Unlimited>();
    {
        std::lock_guard<std::mutex> lock(mutex);
        finished = true;
    }
    changed.notify_one();
    watchdog.join();
    return passed ? 0 : 1;
}
