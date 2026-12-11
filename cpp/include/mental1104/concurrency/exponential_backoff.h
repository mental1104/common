#ifndef MENTAL1104_CONCURRENCY_EXPONENTIAL_BACKOFF_H
#define MENTAL1104_CONCURRENCY_EXPONENTIAL_BACKOFF_H

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <stdexcept>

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

    /// 将毫秒计数转换为时长，再委托主构造函数校验并建立退避序列。
    /// @param initial_ms 初始等待的毫秒数，必须大于或等于零。
    /// @param max_ms 后续基准等待上限的毫秒数，必须大于或等于 initial_ms。
    /// @param factor 每次推进的倍率；取值约束同主构造函数。
    /// @throws std::invalid_argument 转换后的时长或倍率违反上述约束时抛出。
    template <typename Rep1, typename Rep2>
    ExponentialBackoff(Rep1 initial_ms, Rep2 max_ms, int factor = 2)
        : ExponentialBackoff(std::chrono::milliseconds(initial_ms),
              std::chrono::milliseconds(max_ms), factor) {}

    /// 返回本次等待并将内部状态推进到受上限限制的下一次等待。
    /// 在乘法前判断是否需要封顶，避免基准等待的整数乘法溢出。
    /// @return 推进前的基准等待时长。
    std::chrono::milliseconds next();

    /// 推进基准序列后，对本次等待施加抖动；抖动结果可超过基准上限。
    /// @param jitter_ratio 对称抖动比例，范围 [0, 1]；越界抛 invalid_argument。
    ///                    越界时基准序列仍已推进。
    /// @param rng 借用的随机引擎；非零等待且比例非零时推进其状态，不保存引用。
    /// @return 抖动后四舍五入至毫秒、且不小于零的等待时长。
    template <typename UniformRandomBitGenerator>
    std::chrono::milliseconds next(
        double jitter_ratio, UniformRandomBitGenerator &rng) {
        return with_symmetric_jitter(next(), jitter_ratio, rng);
    }

    /// 独立计算对称随机抖动，不读取或修改任何退避实例。
    /// @param delay 基准等待；调用方保证抖动和取整结果可表示。
    /// @param jitter_ratio 对称抖动比例，范围 [0, 1]；越界抛 invalid_argument。
    /// @param rng 借用的随机引擎；采样会推进其状态，不保存引用。
    /// @return 零比例或零时长直接返回 delay，否则返回取整且截断至非负的时长。
    template <typename UniformRandomBitGenerator>
    static std::chrono::milliseconds with_symmetric_jitter(
        std::chrono::milliseconds delay, double jitter_ratio,
        UniformRandomBitGenerator &rng) {
        if (jitter_ratio < 0.0 || jitter_ratio > 1.0) {
            throw std::invalid_argument("jitter_ratio must be in [0, 1]");
        }
        // 无需采样时保留原时长及随机引擎状态。
        if (jitter_ratio == 0.0 || delay.count() == 0) {
            return delay;
        }

        std::uniform_real_distribution<double> multiplier(
            1.0 - jitter_ratio, 1.0 + jitter_ratio);
        auto jittered = static_cast<long long>(
            std::llround(delay.count() * multiplier(rng)));
        return std::chrono::milliseconds(std::max<long long>(0, jittered));
    }

    /// 将下一次等待恢复到构造时的初始值。
    void reset();

private:
    std::chrono::milliseconds initial_;
    std::chrono::milliseconds max_;
    int factor_;
    std::chrono::milliseconds current_;
};

}  // namespace mental1104

#endif
