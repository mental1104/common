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
    /// 建立退避序列；首项使用 initial，后续基准等待受 max_delay 限制。
    /// @param initial 初始等待时间，必须大于或等于零。
    /// @param max_delay 后续基准等待上限，必须大于或等于 initial。
    /// @param factor 每次推进的倍率，必须大于或等于 1。
    /// @throws std::invalid_argument 任一参数违反上述取值约束时抛出。
    ExponentialBackoff(
        std::chrono::milliseconds initial = std::chrono::milliseconds(10),
        std::chrono::milliseconds max_delay = std::chrono::milliseconds(200),
        int factor = 2);

    /// 用两个整数毫秒计数建立退避序列，整数类型可不同，排除 bool。
    /// 两个参数均为时长时使用主构造函数。
    /// @param initial_ms 非负的初始等待计数，须能用 milliseconds::rep 表示。
    /// @param max_ms 基准等待上限，须能用 milliseconds::rep 表示且不小于
    /// initial_ms。
    /// @param factor 每次推进的倍率；取值约束同主构造函数。
    /// @throws std::invalid_argument 计数、时长关系或倍率违反约束时抛出。
    template <typename Rep1, typename Rep2,
        typename std::enable_if<std::is_integral<Rep1>::value &&
                                    std::is_integral<Rep2>::value &&
                                    !std::is_same<Rep1, bool>::value &&
                                    !std::is_same<Rep2, bool>::value,
            int>::type = 0>
    ExponentialBackoff(Rep1 initial_ms, Rep2 max_ms, int factor = 2)
        : ExponentialBackoff(checked_milliseconds(initial_ms),
              checked_milliseconds(max_ms), factor) {}

    /// 返回本次等待并将内部状态推进到受上限限制的下一次等待。
    /// 在乘法前判断是否需要封顶，避免基准等待的整数乘法溢出。
    /// @return 推进前的基准等待时长。
    std::chrono::milliseconds next();

    /// 对当前基准等待施加抖动，成功后将基准序列推进一次。
    /// 参数校验或采样的异常原样传播，退避对象保持原状态。
    /// @param jitter_ratio 有限的对称抖动比例，范围为 [0, 1]。
    /// @param rng 借用的随机引擎。采样异常时，引擎状态由调用方管理。
    /// @return 四舍五入至毫秒的非负时长，可超过基准上限，超出表示范围时饱和。
    /// @throws std::invalid_argument 比例非法时在采样前抛出。
    template <typename UniformRandomBitGenerator>
    std::chrono::milliseconds next(
        double jitter_ratio, UniformRandomBitGenerator &rng) {
        const auto jittered =
            with_symmetric_jitter(this->current_, jitter_ratio, rng);
        this->next();
        return jittered;
    }

    /// 独立计算对称随机抖动，不读取或修改任何退避实例。
    /// @param delay 非负的基准等待时长。
    /// @param jitter_ratio 有限的对称抖动比例，范围为 [0, 1]。
    /// @param rng 借用的随机引擎，仅在采样时推进其状态，不保存引用。
    /// @return 零比例或零时长直接返回 delay，否则四舍五入至毫秒。
    ///         结果非负，超出表示范围时返回 milliseconds::max()。
    /// @throws std::invalid_argument 时长或比例非法时在采样前抛出。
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

    /// 将下一次等待恢复到构造时的初始值。
    void reset();

private:
    /// 验证整数计数后构造毫秒时长。
    /// @param count 非 bool 整数，必须非负且能用 milliseconds::rep 表示。
    /// @return 与计数等值的毫秒时长。
    /// @throws std::invalid_argument 计数为负或超出表示上限时抛出。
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
