// include/mental1104/concurrency/coroutine/coroutine_scheduler.h
#ifndef MENTAL1104_COROUTINE_SCHEDULER_H
#define MENTAL1104_COROUTINE_SCHEDULER_H

#pragma once

#include "mental1104/std/environment/compiler_support.h"

#if M1104_HAS_CXX20

#include <atomic>
#include <chrono>
#include <mutex>
#include <queue>

#include "mental1104/concurrency/coroutine/task.h"
#include "mental1104/concurrency/executor.h"
#include "mental1104/concurrency/thread/thread_util.h" // 为 sleep_for_ms 等

namespace mental1104 {

// 若 async_simple 可用，则提供一个可查询的标记
#if defined(M1104_HAS_ASYNC_SIMPLE)
constexpr bool kHasAsyncSimple = true;
#else
constexpr bool kHasAsyncSimple = false;
#endif

// 协程调度器抽象接口：为将来接入阿里协程池等预留
class ICoroutineScheduler {
public:
  virtual ~ICoroutineScheduler() = default;

  virtual void spawn_task(Task t) = 0;
  virtual void wait_all() = 0;
};

// 基于 IExecutor 的默认 m→n 协程调度器实现
/// 维护就绪任务队列和完成计数的基础调度器，借用 IExecutor。
class BasicCoroutineScheduler : public ICoroutineScheduler {
public:
  explicit BasicCoroutineScheduler(IExecutor &executor,
                                   std::size_t scheduler_workers = 1);

  ~BasicCoroutineScheduler() override;

  void spawn_task(Task t) override;

  void wait_all() override;

  void stop();

private:
  void start(std::size_t workers);

  void scheduler_loop();

private:
  IExecutor &executor_;
  std::queue<Task> ready_;
  std::mutex mutex_;
  std::atomic<bool> stopping_;
  std::atomic<int> pending_;
};

} // namespace mental1104

#endif // __cplusplus >= 202002L

#endif // MENTAL1104_COROUTINE_SCHEDULER_H
