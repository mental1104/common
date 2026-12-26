#include <memory>
#include <type_traits>

#include "mental1104/core/concurrency/thread/thread_util.h"
#include "mental1104/core/debug/timed.h"
#include "mental1104/foundation/std/callable_traits.h"
#include "mental1104/foundation/std/invoke_result_support.h"

namespace {
/// 线程池可以持有不可复制任务；公共结果分析不能继承 Timed 的复制策略。
struct MoveOnlyTask {
    std::unique_ptr<int> value{new int(7)};
    int operator()() { return *this->value; }
};
/// 线程池以右值调用已转入的任务。
struct RvalueTask {
    int operator()() && { return 11; }
};
int increment(int value) noexcept { return value + 1; }
}  // namespace

int main() {
    static_assert(
        std::is_same<mental1104::invoke_result_t<MoveOnlyTask>, int>::value,
        "Move-only invocation result");
    static_assert(
        std::is_same<mental1104::callable_signature_t<decltype(&increment)>,
            int(int)>::value,
        "Noexcept signature normalization");
    static_assert(
        !mental1104::is_std_function_constructible<int(), MoveOnlyTask>::value,
        "Storage policy is distinct from invocation analysis");
    ThreadPool pool(1);
    auto result = pool.submit(MoveOnlyTask());
    if (result.get() != 7) {
        return 1;
    }
    if (pool.submit(RvalueTask()).get() != 11) {
        return 3;
    }
    int notifications = 0;
    /// @param event 当前同步借用事件，计数验证组件仍能发送通知。
    auto timed = mental1104::make_timed(increment,
        [&notifications](const mental1104::TimedEvent &) { ++notifications; });
    if (timed(3) != 4 || notifications != 2) {
        return 2;
    }
    return 0;
}
