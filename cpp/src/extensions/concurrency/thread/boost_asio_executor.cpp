#include "mental1104/extensions/concurrency/thread/boost_asio_executor.h"

namespace mental1104 {

BoostAsioExecutor::BoostAsioExecutor(std::size_t thread_count)
    : pool_(thread_count) {}

void BoostAsioExecutor::execute(std::function<void()> fn) {
    boost::asio::post(this->pool_, std::move(fn));
}

#if defined(M1104_HAS_ASYNC_SIMPLE)

bool BoostAsioExecutor::schedule(async_simple::Executor::Func func) {
    boost::asio::post(this->pool_, std::move(func));
    return true;
}

#endif

}  // namespace mental1104
