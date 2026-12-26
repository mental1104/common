#include <future>

#include "mental1104/composition/concurrency/mn/mn_coroutine_pool.h"
#include "mental1104/composition/concurrency/thread/thread_pool_executor.h"
#include "mental1104/core/string/string_utils.h"
#include "mental1104/foundation/std/environment/compiler_support.h"

int main() {
    // 任务借用 promise，退出作用域时线程池等待工作线程结束。
    std::promise<std::string> result;
    auto value = result.get_future();
    {
        mental1104::ThreadPoolExecutor pool(1);
        pool.execute([&] { result.set_value(mental1104::to_lower("Core")); });
    }
    if (value.get() != "core") return 1;
#if M1104_HAS_CXX20
    mental1104::MnCoroutinePool pool(1);
    pool.wait_all();
#endif
    return 0;
}
