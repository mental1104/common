// include/mental1104/extensions/concurrency/coroutine/async_simple_scheduler.h
#ifndef MENTAL1104_ASYNC_SIMPLE_SCHEDULER_H
#define MENTAL1104_ASYNC_SIMPLE_SCHEDULER_H

#pragma once

#include "mental1104/foundation/std/environment/compiler_support.h"

#if M1104_HAS_CXX20

namespace mental1104 {
#if defined(M1104_HAS_ASYNC_SIMPLE)
constexpr bool kHasAsyncSimple = true;
#else
constexpr bool kHasAsyncSimple = false;
#endif
}  // namespace mental1104

#if defined(M1104_HAS_ASYNC_SIMPLE)

#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>

#include "async_simple/Executor.h"
#include "mental1104/composition/concurrency/coroutine/coroutine_scheduler.h"

namespace mental1104 {

class ThreadPoolExecutor;

// 使用 async_simple::Executor 适配 ICoroutineScheduler
/// 通过 async_simple 执行器恢复任务，并维护待完成计数与等待条件。
class AsyncSimpleCoroutineScheduler : public ICoroutineScheduler {
public:
    explicit AsyncSimpleCoroutineScheduler(
        std::shared_ptr<async_simple::Executor> exec);

    explicit AsyncSimpleCoroutineScheduler(
        std::shared_ptr<ThreadPoolExecutor> exec);

    void spawn_task(Task t) override;

    void wait_all() override;

private:
    void schedule_resume(std::shared_ptr<Task> task);

private:
    std::shared_ptr<async_simple::Executor> exec_;
    std::atomic<int> pending_;
    std::mutex mu_;
    std::condition_variable cv_;
};

}  // namespace mental1104

#endif  // async_simple available

#endif  // __cplusplus >= 202002L

#endif  // MENTAL1104_ASYNC_SIMPLE_SCHEDULER_H
