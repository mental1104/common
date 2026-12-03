#include <gtest/gtest.h>

#include <chrono>
#include <random>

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
