// include/mental1104/core/concurrency/thread/thread_util.h
#ifndef MENTAL1104_THREAD_UTILS_H
#define MENTAL1104_THREAD_UTILS_H

#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "mental1104/foundation/std/invoke_result_support.h"

namespace mental1104 {

template <typename Rep, typename Period>
inline void sleep_for(const std::chrono::duration<Rep, Period> &dur) {
    std::this_thread::sleep_for(dur);
}

inline void sleep_for(int ms) { sleep_for(std::chrono::milliseconds(ms)); }

inline void sleep_for_ms(int ms) { sleep_for(ms); }

}  // namespace mental1104

// ===================== ThreadPool 声明（实现放到 .cpp） =====================

/// 持有工作线程和任务队列，模板入口保留结果类型，队列同步由库负责。
class ThreadPool {
public:
    explicit ThreadPool(size_t numThreads);
    ~ThreadPool();

    template <typename F, typename... Args>
    auto submit(F &&f,
        Args &&...args) -> std::future<mental1104::invoke_result_t<F, Args...>>;

private:
    void enqueue(std::function<void()> task);

    std::vector<std::thread> workers;
    std::queue<std::function<void()>> tasks;

    std::mutex queueMutex;
    std::condition_variable condition;
    bool stop;
};

template <typename F, typename... Args>
auto ThreadPool::submit(F &&f,
    Args &&...args) -> std::future<mental1104::invoke_result_t<F, Args...>> {
    using ReturnType = mental1104::invoke_result_t<F, Args...>;

    auto bound = [func = std::forward<F>(f),
                     args_tuple = std::make_tuple(
                         std::forward<Args>(args)...)]() mutable -> ReturnType {
        return std::apply(std::move(func), std::move(args_tuple));
    };
#if defined(_MSVC_STL_VERSION) && _MSVC_STL_VERSION == 142
    // VS 2019 的 packaged_task 内部要求目标可复制。只复制共享句柄，
    // 任务对象仍由一次提交独占并且只调用一次。
    auto callable = std::make_shared<decltype(bound)>(std::move(bound));
    auto task = std::make_shared<std::packaged_task<ReturnType()>>(
        [callable]() -> ReturnType { return (*callable)(); });
#else
    auto task =
        std::make_shared<std::packaged_task<ReturnType()>>(std::move(bound));
#endif

    std::future<ReturnType> result = task->get_future();
    // 任务包装保留具体结果类型，入队同步由库中的固定签名核心负责。
    this->enqueue([task]() { (*task)(); });

    return result;
}

#endif  // MENTAL1104_THREAD_UTILS_H
