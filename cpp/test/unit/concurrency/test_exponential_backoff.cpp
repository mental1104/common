#include <gtest/gtest.h>

#include <chrono>
#include <random>
#include <stdexcept>

#include "mental1104/concurrency/exponential_backoff.h"

/// 从生成等待到封顶、重置，演示调用方自行执行等待的完整使用流程。
TEST(ExponentialBackoffTest, BasicSequenceAndCap) {
    using std::chrono::milliseconds;
    // 建立独立序列；next 仅计算时长，不会阻塞线程。
    mental1104::ExponentialBackoff backoff(
        milliseconds(10), milliseconds(50), 2);
    EXPECT_EQ(backoff.next(), milliseconds(10));
    EXPECT_EQ(backoff.next(), milliseconds(20));
    EXPECT_EQ(backoff.next(), milliseconds(40));
    EXPECT_EQ(backoff.next(), milliseconds(50));
    EXPECT_EQ(backoff.next(), milliseconds(50));

    // 成功后重置；随机引擎由调用方持有，零抖动得到确定的初始等待。
    backoff.reset();
    std::mt19937 rng(123);
    EXPECT_EQ(backoff.next(0.0, rng), milliseconds(10));
}

/// 验证多次推进后仍可恢复初始等待。
TEST(ExponentialBackoffTest, Reset) {
    using std::chrono::milliseconds;
    mental1104::ExponentialBackoff backoff(
        milliseconds(5), milliseconds(20), 3);
    backoff.next();  // 5
    backoff.next();  // 15
    backoff.next();  // 20 capped
    backoff.reset();
    EXPECT_EQ(backoff.next(), milliseconds(5));  // 重置回初始
}

/// 验证毫秒计数构造、默认参数及封顶行为。
TEST(ExponentialBackoffTest, IntegralCtorDefaultsAndCap) {
    mental1104::ExponentialBackoff backoff_int(5, 12);  // 默认 factor=2
    EXPECT_EQ(backoff_int.next(), std::chrono::milliseconds(5));
    EXPECT_EQ(backoff_int.next(), std::chrono::milliseconds(10));
    EXPECT_EQ(backoff_int.next(), std::chrono::milliseconds(12));  // capped
    mental1104::ExponentialBackoff backoff_default;  // 使用默认参数 10,200,2
    EXPECT_EQ(backoff_default.next(), std::chrono::milliseconds(10));
}

/// 验证时长构造拒绝非法的初始值、上限和倍率。
TEST(ExponentialBackoffTest, DurationCtorRejectsInvalidArguments) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;

    EXPECT_THROW(ExponentialBackoff(milliseconds(-1), milliseconds(10), 2),
        std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(milliseconds(0), milliseconds(-1), 2),
        std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(milliseconds(10), milliseconds(5), 2),
        std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(milliseconds(5), milliseconds(10), 0),
        std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(milliseconds(5), milliseconds(10), -1),
        std::invalid_argument);
}

/// 验证毫秒计数构造同样校验初始值、上限和倍率。
TEST(ExponentialBackoffTest, IntegralCtorRejectsInvalidArguments) {
    using mental1104::ExponentialBackoff;

    EXPECT_THROW(ExponentialBackoff(-1, 10), std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(10, 5), std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(5, 10, 0), std::invalid_argument);
}

/// 验证零初始值、单位倍率和初始值等于上限时，连续推进仍得到初始等待。
TEST(ExponentialBackoffTest, AcceptsBoundaryArguments) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;

    ExponentialBackoff zero_initial(0, 10, 2);
    EXPECT_EQ(zero_initial.next(), milliseconds(0));
    EXPECT_EQ(zero_initial.next(), milliseconds(0));

    ExponentialBackoff unit_factor(5, 10, 1);
    EXPECT_EQ(unit_factor.next(), milliseconds(5));
    EXPECT_EQ(unit_factor.next(), milliseconds(5));

    ExponentialBackoff initial_at_cap(10, 10, 2);
    EXPECT_EQ(initial_at_cap.next(), milliseconds(10));
    EXPECT_EQ(initial_at_cap.next(), milliseconds(10));
}

/// 验证乘积超出毫秒表示范围时直接封顶，重置后可重新推进。
TEST(ExponentialBackoffTest, SaturatesAtMaximumDurationAndResets) {
    using std::chrono::milliseconds;
    const auto max_delay = milliseconds::max();
    const auto initial = max_delay / 2 + milliseconds(1);
    mental1104::ExponentialBackoff backoff(initial, max_delay, 2);

    EXPECT_EQ(backoff.next(), initial);
    EXPECT_EQ(backoff.next(), max_delay);
    EXPECT_EQ(backoff.next(), max_delay);
    EXPECT_EQ(backoff.next(), max_delay);

    backoff.reset();
    EXPECT_EQ(backoff.next(), initial);
    EXPECT_EQ(backoff.next(), max_delay);
}

/// 验证乘积恰好等于上限时准确到达上限。
TEST(ExponentialBackoffTest, ReachesCapExactly) {
    using std::chrono::milliseconds;
    mental1104::ExponentialBackoff backoff(5, 10, 2);

    EXPECT_EQ(backoff.next(), milliseconds(5));
    EXPECT_EQ(backoff.next(), milliseconds(10));
    EXPECT_EQ(backoff.next(), milliseconds(10));
}

/// 验证上限除以倍率有余数时，等于商的当前值仍可安全相乘。
TEST(ExponentialBackoffTest, MultipliesAtQuotientWhenCapHasRemainder) {
    using std::chrono::milliseconds;
    mental1104::ExponentialBackoff backoff(5, 11, 2);

    EXPECT_EQ(backoff.next(), milliseconds(5));
    EXPECT_EQ(backoff.next(), milliseconds(10));
    EXPECT_EQ(backoff.next(), milliseconds(11));
}

/// 验证极大上限下，单位倍率和零初始值均保持各自的等待时长。
TEST(ExponentialBackoffTest, PreservesUnitFactorAndZeroAtMaximumCap) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;
    const auto max_delay = milliseconds::max();
    ExponentialBackoff unit_factor(max_delay, max_delay, 1);
    ExponentialBackoff zero_initial(milliseconds::zero(), max_delay, 2);

    EXPECT_EQ(unit_factor.next(), max_delay);
    EXPECT_EQ(unit_factor.next(), max_delay);
    EXPECT_EQ(zero_initial.next(), milliseconds::zero());
    EXPECT_EQ(zero_initial.next(), milliseconds::zero());
}

/// 验证关闭抖动后仍沿基准序列推进。
TEST(ExponentialBackoffTest, SymmetricJitterKeepsZeroRatioDeterministic) {
    std::mt19937 rng(123);
    mental1104::ExponentialBackoff backoff(10, 50, 2);

    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(10));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(20));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(40));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(50));
}

/// 验证抖动围绕基准上限采样，结果允许超过基准上限。
TEST(ExponentialBackoffTest, SymmetricJitterStaysWithinConfiguredWindow) {
    std::mt19937 rng(123);
    mental1104::ExponentialBackoff backoff(100, 100, 2);

    for (int i = 0; i < 1000; ++i) {
        auto delay = backoff.next(0.2, rng);
        EXPECT_GE(delay, std::chrono::milliseconds(80));
        EXPECT_LE(delay, std::chrono::milliseconds(120));
    }
}

/// 验证越界抖动比例保持原有异常契约。
TEST(ExponentialBackoffTest, SymmetricJitterRejectsInvalidRatio) {
    std::mt19937 rng(123);
    mental1104::ExponentialBackoff backoff(10, 50, 2);

    EXPECT_THROW((void)backoff.next(-0.1, rng), std::invalid_argument);
    EXPECT_THROW((void)backoff.next(1.1, rng), std::invalid_argument);
}
