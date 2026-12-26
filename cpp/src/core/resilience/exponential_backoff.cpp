#include "mental1104/core/resilience/exponential_backoff.h"

namespace mental1104 {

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

void ExponentialBackoff::reset() { this->current_ = this->initial_; }

}  // namespace mental1104
