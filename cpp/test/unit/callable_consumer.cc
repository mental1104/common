#include <memory>
#include <type_traits>

#include "mental1104/concurrency/thread/thread_util.h"
#include "mental1104/std/callable_traits.h"
#include "mental1104/std/compat/invoke_result_support.h"
#include "mental1104/timed.h"

namespace {
/// 线程池可以持有不可复制任务；公共结果分析不能继承 Timed 的复制策略。
struct MoveOnlyTask {
    std::unique_ptr<int> value{new int(7)};
    /// @return 独占资源保存的整数，不转移资源。
    int operator()() { return *this->value; }
};
/// 新标准的线程池 apply 分支允许右值限定任务；旧 bind 分支不扩大能力。
struct RvalueTask {
    /// @return 固定结果，用来核对右值调用类别。
    int operator()() && { return 11; }
};
/// 用 noexcept 声明验证各标准及安装头的签名归一化。
/// @param value 输入整数。
/// @return 输入增加一后的值。
int increment(int value) noexcept { return value + 1; }
}  // namespace

/// 独立消费公开头与已编译实现，验证类型推导和两个组件的调用语义。
/// @return 全部契约成立时为零，否则为失败阶段的非零编号。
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
#if M1104_HAS_CXX17
    if (pool.submit(RvalueTask()).get() != 11) {
        return 3;
    }
#endif
    int notifications = 0;
    /// @param event 当前同步借用事件，计数验证组件仍能发送通知。
    auto timed = mental1104::make_timed(increment, "Installed",
        [&notifications](const mental1104::TimedEvent &) { ++notifications; });
    if (timed(3) != 4 || notifications != 2) {
        return 2;
    }
    return 0;
}
