#ifndef MENTAL1104_CONCURRENCY_EXPONENTIAL_BACKOFF_H
#define MENTAL1104_CONCURRENCY_EXPONENTIAL_BACKOFF_H

#include <chrono>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <type_traits>

namespace mental1104 {

/// 维护指数退避序列，并可对本次等待施加对称随机抖动；不执行实际等待。
/// 实例不提供内部同步，共享实例的调用方须自行串行化访问。
class ExponentialBackoff {
public:
    ExponentialBackoff(
        std::chrono::milliseconds initial = std::chrono::milliseconds(10),
        std::chrono::milliseconds max_delay = std::chrono::milliseconds(200),
        int factor = 2);

    template <typename Rep1, typename Rep2,
        typename std::enable_if<std::is_integral<Rep1>::value &&
                                    std::is_integral<Rep2>::value &&
                                    !std::is_same<Rep1, bool>::value &&
                                    !std::is_same<Rep2, bool>::value,
            int>::type = 0>
    ExponentialBackoff(Rep1 initial_ms, Rep2 max_ms, int factor = 2)
        : ExponentialBackoff(checked_milliseconds(initial_ms),
              checked_milliseconds(max_ms), factor) {}

    std::chrono::milliseconds next();

    template <typename UniformRandomBitGenerator>
    std::chrono::milliseconds next(
        double jitter_ratio, UniformRandomBitGenerator &rng) {
        const auto jittered =
            with_symmetric_jitter(this->current_, jitter_ratio, rng);
        this->next();
        return jittered;
    }

    template <typename UniformRandomBitGenerator>
    static std::chrono::milliseconds with_symmetric_jitter(
        std::chrono::milliseconds delay, double jitter_ratio,
        UniformRandomBitGenerator &rng) {
        using std::chrono::milliseconds;
        if (!std::isfinite(jitter_ratio) || jitter_ratio < 0.0 ||
            jitter_ratio > 1.0) {
            throw std::invalid_argument(
                "jitter_ratio must be finite and in [0, 1]");
        }
        if (delay < milliseconds::zero()) {
            throw std::invalid_argument("delay must be >= 0");
        }
        // 无需采样时保留原时长及随机引擎状态。
        if (jitter_ratio == 0.0 || delay.count() == 0) {
            return delay;
        }

        std::uniform_real_distribution<double> multiplier(
            1.0 - jitter_ratio, 1.0 + jitter_ratio);
        const double rounded =
            std::round(static_cast<double>(delay.count()) * multiplier(rng));
        // 最大计数转成 double 可能向上舍入。用精确的 2^digits 作排他上界。
        const double upper_bound =
            std::ldexp(1.0, std::numeric_limits<milliseconds::rep>::digits);
        if (rounded >= upper_bound) {
            return milliseconds::max();
        }
        return milliseconds(static_cast<milliseconds::rep>(rounded));
    }

    void reset();

private:
    template <typename Rep>
    static std::chrono::milliseconds checked_milliseconds(Rep count) {
        using std::chrono::milliseconds;
        using UnsignedCount = typename std::make_unsigned<Rep>::type;
        using UnsignedMillisecondsRep =
            typename std::make_unsigned<milliseconds::rep>::type;
        const auto max_count =
            static_cast<UnsignedMillisecondsRep>(milliseconds::max().count());

        // 先排除负值，再按对应的无符号类型比较，保留两边的完整取值范围。
        if (count < Rep{0} || static_cast<UnsignedCount>(count) > max_count) {
            throw std::invalid_argument(
                "millisecond count must be nonnegative and fit "
                "milliseconds::rep");
        }
        return milliseconds(static_cast<milliseconds::rep>(count));
    }

    std::chrono::milliseconds initial_;
    std::chrono::milliseconds max_;
    int factor_;
    std::chrono::milliseconds current_;
};

}  // namespace mental1104

#endif
