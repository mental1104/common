#include "mental1104/concurrency/exponential_backoff.h"

namespace mental1104 {

/// 建立带上限的指数退避序列。
/// @param initial 初始等待时间，必须大于或等于零。
/// @param max_delay 后续等待上限，必须大于或等于 initial。
/// @param factor 每次推进的倍率，必须大于或等于 1。
/// @throws std::invalid_argument 任一参数违反上述取值约束时抛出。
ExponentialBackoff::ExponentialBackoff(std::chrono::milliseconds initial,
    std::chrono::milliseconds max_delay, int factor)
    : initial_(initial), max_(max_delay), factor_(factor), current_(initial) {
    if (initial < std::chrono::milliseconds::zero()) {
        throw std::invalid_argument("initial must be >= 0");
    }
    if (max_delay < initial) {
        throw std::invalid_argument("max_delay must be >= initial");
    }
    if (factor < 1) {
        throw std::invalid_argument("factor must be >= 1");
    }
}

/// 返回本次等待并将内部状态推进到受上限限制的下一次等待。
/// @return 推进前的等待时长。
std::chrono::milliseconds ExponentialBackoff::next() {
    const auto delay = this->current_;
    // 计数非负且倍率为正，超过向下取整的商就直接封顶，避免先计算乘积。
    if (delay.count() > this->max_.count() / this->factor_) {
        this->current_ = this->max_;
    } else {
        this->current_ =
            std::chrono::milliseconds(delay.count() * this->factor_);
    }
    return delay;
}

/// 将下一次等待恢复到构造时的初始值。
void ExponentialBackoff::reset() { this->current_ = this->initial_; }

}  // namespace mental1104
