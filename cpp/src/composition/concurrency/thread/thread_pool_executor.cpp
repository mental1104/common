#include "mental1104/composition/concurrency/thread/thread_pool_executor.h"

namespace mental1104 {

ThreadPoolExecutor::ThreadPoolExecutor(std::size_t thread_count)
    : pool_(thread_count) {}

void ThreadPoolExecutor::execute(std::function<void()> fn) {
    this->pool_.submit(std::move(fn));
}

}  // namespace mental1104
