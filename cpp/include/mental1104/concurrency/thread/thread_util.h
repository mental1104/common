// include/mental1104/concurrency/thread/thread_util.h
#ifndef MENTAL1104_THREAD_UTILS_H
#define MENTAL1104_THREAD_UTILS_H

#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "mental1104/std/compat/invoke_result_support.h"

namespace mental1104 {
// ===================== 基本 sleep 工具 =====================

template <typename Rep, typename Period>
inline void sleep_for(const std::chrono::duration<Rep, Period> &dur) {
  std::this_thread::sleep_for(dur);
}

inline void sleep_for(int ms) { sleep_for(std::chrono::milliseconds(ms)); }

inline void sleep_for_ms(int ms) { sleep_for(ms); }

} // namespace mental1104

// ===================== ThreadPool 声明（实现放到 .cpp） =====================

/// 持有工作线程和任务队列，模板入口保留结果类型，队列同步由库负责。
class ThreadPool {
public:
  explicit ThreadPool(size_t numThreads);
  ~ThreadPool();

  /// 提交目标，按传入 F/Args 的原始类别推导 future 结果，不要求目标可复制。
  /// @param f 转入任务的目标；执行适配沿用 C++17 的 apply 或旧标准的 bind。
  /// @param args 转入任务的参数，引用共享需使用 std::ref 等既有方式显式表达。
  /// @return 持有结果或目标异常的 future，调用方通过 get 等待并读取。
  template <typename F, typename... Args>
  auto submit(F &&f,
      Args &&...args) -> std::future<mental1104::invoke_result_t<F, Args...>>;

  private:
  /// 将已适配成 void() 的任务放入队列，并唤醒一个工作线程。
  /// @param task 转移到队列的可调用对象；异常行为沿用容器操作。
  void enqueue(std::function<void()> task);

  std::vector<std::thread> workers;
  std::queue<std::function<void()>> tasks;

  std::mutex queueMutex;
  std::condition_variable condition;
  bool stop;
};

// 模板实现必须留在头文件
template <typename F, typename... Args>
auto ThreadPool::submit(F &&f,
    Args &&...args) -> std::future<mental1104::invoke_result_t<F, Args...>> {
    using ReturnType = mental1104::invoke_result_t<F, Args...>;

#if M1104_HAS_CXX17
    auto bound = [func = std::forward<F>(f),
                     args_tuple = std::make_tuple(
                         std::forward<Args>(args)...)]() mutable -> ReturnType {
        return std::apply(std::move(func), std::move(args_tuple));
    };
    auto task =
        std::make_shared<std::packaged_task<ReturnType()>>(std::move(bound));
#else
    auto task = std::make_shared<std::packaged_task<ReturnType()>>(
        std::bind(std::forward<F>(f), std::forward<Args>(args)...));
#endif

    std::future<ReturnType> result = task->get_future();
    // 任务包装保留具体结果类型，入队同步由库中的固定签名核心负责。
    this->enqueue([task]() { (*task)(); });

    return result;
}

#endif  // MENTAL1104_THREAD_UTILS_H
