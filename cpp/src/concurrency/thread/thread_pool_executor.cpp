#include "mental1104/concurrency/thread/thread_pool_executor.h"

namespace mental1104 {

ThreadPoolExecutor::ThreadPoolExecutor(std::size_t thread_count)
    : pool_(thread_count) {}

void ThreadPoolExecutor::execute(std::function<void()> fn) {
  this->pool_.submit(std::move(fn));
}

#if defined(M1104_HAS_ASYNC_SIMPLE)

bool ThreadPoolExecutor::schedule(async_simple::Executor::Func func) {
  this->pool_.submit(std::move(func));
  return true;
}

#endif

} // namespace mental1104
