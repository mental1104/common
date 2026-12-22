// include/mental1104/composition/concurrency/mn/mn_coroutine_pool.h
#ifndef MENTAL1104_MN_COROUTINE_POOL_H
#define MENTAL1104_MN_COROUTINE_POOL_H

#pragma once

#if __cplusplus >= 202002L

#include <memory>
#include <type_traits>

#include "mental1104/composition/concurrency/coroutine/coroutine_scheduler.h"
#include "mental1104/core/concurrency/executor.h"
#include "mental1104/composition/concurrency/thread/thread_pool_executor.h"
#include "mental1104/core/concurrency/thread/thread_util.h"

namespace mental1104 {

namespace detail {

template <class Scheduler, class ExecutorAdapter>
Scheduler make_scheduler(ExecutorAdapter &exec,
                         const std::shared_ptr<ExecutorAdapter> &exec_ptr,
                         std::size_t thread_count,
                         std::size_t scheduler_workers) {
  using ExecRef = ExecutorAdapter &;

  if constexpr (std::is_constructible_v<Scheduler, ExecRef, std::size_t>) {
    const std::size_t workers =
        scheduler_workers == 0 ? thread_count : scheduler_workers;
    return Scheduler(exec, workers);
  } else if constexpr (std::is_constructible_v<Scheduler, ExecRef>) {
    return Scheduler(exec);
  } else if constexpr (std::is_constructible_v<
                           Scheduler, std::shared_ptr<ExecutorAdapter>>) {
    return Scheduler(exec_ptr);
  } else {
    static_assert(sizeof(Scheduler) == 0,
                  "Unsupported scheduler constructor for MnCoroutinePoolT");
  }
}

} // namespace detail

template <class ExecutorAdapter, class Scheduler = BasicCoroutineScheduler>
class MnCoroutinePoolT {
public:
  explicit MnCoroutinePoolT(std::size_t thread_count,
                            std::size_t scheduler_workers = 0)
      : executor_(std::make_shared<ExecutorAdapter>(thread_count)),
        scheduler_(detail::make_scheduler<Scheduler>(
            *executor_, executor_, thread_count, scheduler_workers)) {
    static_assert(std::is_base_of_v<IExecutor, ExecutorAdapter>,
                  "ExecutorAdapter must derive from IExecutor");
    static_assert(std::is_base_of_v<ICoroutineScheduler, Scheduler>,
                  "Scheduler must implement ICoroutineScheduler");
  }

  void spawn(Task t) { scheduler_.spawn_task(std::move(t)); }

  void wait_all() { scheduler_.wait_all(); }

  Scheduler &scheduler() { return scheduler_; }
  ExecutorAdapter &executor() { return *executor_; }
  std::shared_ptr<ExecutorAdapter> executor_ptr() { return executor_; }

private:
  std::shared_ptr<ExecutorAdapter> executor_; // 封装底层线程池的执行器
  Scheduler scheduler_;                       // 调度 m 个协程
};

// 默认实现：自研 ThreadPool + Basic 调度
using MnCoroutinePool =
    MnCoroutinePoolT<ThreadPoolExecutor, BasicCoroutineScheduler>;

} // namespace mental1104

#endif // __cplusplus >= 202002L

#endif // MENTAL1104_MN_COROUTINE_POOL_H
