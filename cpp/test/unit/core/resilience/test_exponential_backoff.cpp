#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <type_traits>

#include "mental1104/core/resilience/exponential_backoff.h"

namespace {

/// 固定输出一个合法引擎样本，用于选取均匀分布两端的值。
struct FixedJitterEngine {
    using result_type = std::uint32_t;

    static constexpr result_type min() { return 0; }

    static constexpr result_type max() {
        return std::numeric_limits<result_type>::max();
    }

    result_type operator()() const { return sample; }

    result_type sample;
};

/// 记录采样调用并抛出异常，用于区分退避对象和引擎的状态。
struct ThrowingJitterEngine {
    using result_type = FixedJitterEngine::result_type;

    static constexpr result_type min() { return FixedJitterEngine::min(); }

    static constexpr result_type max() { return FixedJitterEngine::max(); }

    result_type operator()() {
        ++calls;
        throw std::runtime_error("jitter sampling failed");
    }

    int calls = 0;
};

}  // namespace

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

namespace {

/// 可隐式转成整数的枚举，用于验证计数入口只接受整数类型。
enum DelayCount { kDelayCount = 10 };

using mental1104::ExponentialBackoff;
using std::chrono::milliseconds;
using std::chrono::seconds;

static_assert(std::is_constructible<ExponentialBackoff, short, int>::value,
    "signed integral counts must be accepted");
static_assert(std::is_constructible<ExponentialBackoff, unsigned short,
                  unsigned long>::value,
    "unsigned integral counts must be accepted");
static_assert(std::is_constructible<ExponentialBackoff, short,
                  unsigned long long>::value &&
                  std::is_constructible<ExponentialBackoff, unsigned short,
                      long, int>::value,
    "mixed integral counts must be accepted in either order");
static_assert(!std::is_constructible<ExponentialBackoff, bool, int>::value &&
                  !std::is_constructible<ExponentialBackoff, int, bool>::value,
    "bool must be rejected in either count");
static_assert(!std::is_constructible<ExponentialBackoff, double, int>::value &&
                  !std::is_constructible<ExponentialBackoff, int, float>::value,
    "floating-point counts must be rejected");
static_assert(
    !std::is_constructible<ExponentialBackoff, DelayCount, int>::value,
    "enumeration counts must be rejected");
static_assert(
    !std::is_constructible<ExponentialBackoff, milliseconds, int>::value &&
        !std::is_constructible<ExponentialBackoff, int, milliseconds>::value,
    "duration and integral counts must not be mixed");
static_assert(std::is_constructible<ExponentialBackoff, milliseconds,
                  milliseconds>::value &&
                  std::is_constructible<ExponentialBackoff, seconds,
                      milliseconds, int>::value,
    "implicitly convertible durations must retain the duration constructor");

}  // namespace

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

TEST(ExponentialBackoffTest, IntegralCtorDefaultsAndCap) {
    mental1104::ExponentialBackoff backoff_int(5, 12);  // 默认 factor=2
    EXPECT_EQ(backoff_int.next(), std::chrono::milliseconds(5));
    EXPECT_EQ(backoff_int.next(), std::chrono::milliseconds(10));
    EXPECT_EQ(backoff_int.next(), std::chrono::milliseconds(12));  // capped
    mental1104::ExponentialBackoff backoff_default;  // 使用默认参数 10,200,2
    EXPECT_EQ(backoff_default.next(), std::chrono::milliseconds(10));
}

TEST(ExponentialBackoffTest, IntegralCtorAcceptsMixedCounts) {
    const short signed_initial = 5;
    const unsigned short unsigned_initial = 5;
    ExponentialBackoff signed_first(signed_initial, 12ULL);
    ExponentialBackoff unsigned_first(unsigned_initial, 12L);

    EXPECT_EQ(signed_first.next(), milliseconds(5));
    EXPECT_EQ(signed_first.next(), milliseconds(10));
    EXPECT_EQ(signed_first.next(), milliseconds(12));
    EXPECT_EQ(unsigned_first.next(), milliseconds(5));
    EXPECT_EQ(unsigned_first.next(), milliseconds(10));
    EXPECT_EQ(unsigned_first.next(), milliseconds(12));
}

TEST(ExponentialBackoffTest, IntegralCtorChecksRepresentationBounds) {
    using UnsignedRep = typename std::make_unsigned<milliseconds::rep>::type;
    const auto limit = milliseconds::max();
    const auto unsigned_limit = static_cast<UnsignedRep>(limit.count());
    const auto out_of_range = unsigned_limit + UnsignedRep{1};
    ExponentialBackoff backoff(limit.count(), unsigned_limit);

    EXPECT_EQ(backoff.next(), limit);
    EXPECT_EQ(backoff.next(), limit);
    EXPECT_THROW(ExponentialBackoff(out_of_range, unsigned_limit),
        std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(0, out_of_range), std::invalid_argument);
}

TEST(ExponentialBackoffTest, DurationCtorAcceptsImplicitDurationConversion) {
    ExponentialBackoff backoff(seconds(1), milliseconds(1500), 2);

    EXPECT_EQ(backoff.next(), milliseconds(1000));
    EXPECT_EQ(backoff.next(), milliseconds(1500));
}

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

TEST(ExponentialBackoffTest, IntegralCtorRejectsInvalidArguments) {
    using mental1104::ExponentialBackoff;

    EXPECT_THROW(ExponentialBackoff(-1, 10), std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(0U, -1), std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(10, 5), std::invalid_argument);
    EXPECT_THROW(ExponentialBackoff(5, 10, 0), std::invalid_argument);
}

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

TEST(ExponentialBackoffTest, ReachesCapExactly) {
    using std::chrono::milliseconds;
    mental1104::ExponentialBackoff backoff(5, 10, 2);

    EXPECT_EQ(backoff.next(), milliseconds(5));
    EXPECT_EQ(backoff.next(), milliseconds(10));
    EXPECT_EQ(backoff.next(), milliseconds(10));
}

TEST(ExponentialBackoffTest, MultipliesAtQuotientWhenCapHasRemainder) {
    using std::chrono::milliseconds;
    mental1104::ExponentialBackoff backoff(5, 11, 2);

    EXPECT_EQ(backoff.next(), milliseconds(5));
    EXPECT_EQ(backoff.next(), milliseconds(10));
    EXPECT_EQ(backoff.next(), milliseconds(11));
}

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

TEST(ExponentialBackoffTest, SymmetricJitterKeepsZeroRatioDeterministic) {
    std::mt19937 rng(123);
    const auto original_rng = rng;
    mental1104::ExponentialBackoff backoff(10, 50, 2);

    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(10));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(20));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(40));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(50));
    EXPECT_EQ(backoff.next(0.0, rng), std::chrono::milliseconds(50));
    EXPECT_TRUE(rng == original_rng);
}

TEST(ExponentialBackoffTest, SymmetricJitterKeepsZeroDelayDeterministic) {
    std::mt19937 rng(123);
    const auto original_rng = rng;
    mental1104::ExponentialBackoff backoff(0, 50, 2);

    EXPECT_EQ(backoff.next(0.5, rng), std::chrono::milliseconds::zero());
    EXPECT_EQ(backoff.next(0.5, rng), std::chrono::milliseconds::zero());
    EXPECT_TRUE(rng == original_rng);
}

TEST(ExponentialBackoffTest, SymmetricJitterStaysWithinConfiguredWindow) {
    std::mt19937 rng(123);
    mental1104::ExponentialBackoff backoff(100, 100, 2);

    for (int i = 0; i < 1000; ++i) {
        auto delay = backoff.next(0.2, rng);
        EXPECT_GE(delay, std::chrono::milliseconds(80));
        EXPECT_LE(delay, std::chrono::milliseconds(120));
    }
}

TEST(ExponentialBackoffTest, SymmetricJitterPreservesStateOnInvalidRatio) {
    using std::chrono::milliseconds;
    const double invalid_ratios[] = {-0.1, 1.1,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity()};
    std::mt19937 rng(123);
    const auto original_rng = rng;

    for (const double ratio : invalid_ratios) {
        SCOPED_TRACE(ratio);
        mental1104::ExponentialBackoff backoff(10, 50, 2);
        ASSERT_EQ(backoff.next(), milliseconds(10));
        EXPECT_THROW((void)backoff.next(ratio, rng), std::invalid_argument);
        EXPECT_EQ(backoff.next(), milliseconds(20));
        EXPECT_TRUE(rng == original_rng);
    }
}

TEST(ExponentialBackoffTest, SymmetricJitterPreservesBackoffOnSamplingFailure) {
    using std::chrono::milliseconds;
    ThrowingJitterEngine rng;
    mental1104::ExponentialBackoff backoff(10, 50, 2);

    ASSERT_EQ(backoff.next(), milliseconds(10));
    EXPECT_THROW((void)backoff.next(0.5, rng), std::runtime_error);
    EXPECT_EQ(rng.calls, 1);
    EXPECT_EQ(backoff.next(), milliseconds(20));
    EXPECT_EQ(backoff.next(), milliseconds(40));
}

TEST(ExponentialBackoffTest,
    IndependentJitterRejectsInvalidRatiosBeforeSampling) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;
    const double invalid_ratios[] = {-0.1, 1.1,
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity()};
    std::mt19937 rng(123);
    const auto original_rng = rng;

    for (const double ratio : invalid_ratios) {
        SCOPED_TRACE(ratio);
        EXPECT_THROW(ExponentialBackoff::with_symmetric_jitter(
                         milliseconds(10), ratio, rng),
            std::invalid_argument);
        EXPECT_THROW(ExponentialBackoff::with_symmetric_jitter(
                         milliseconds::zero(), ratio, rng),
            std::invalid_argument);
    }
    EXPECT_TRUE(rng == original_rng);
}

TEST(ExponentialBackoffTest,
    IndependentJitterRejectsNegativeDelayBeforeSampling) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;
    std::mt19937 rng(123);
    const auto original_rng = rng;

    EXPECT_THROW(
        ExponentialBackoff::with_symmetric_jitter(milliseconds(-1), 0.0, rng),
        std::invalid_argument);
    EXPECT_THROW(
        ExponentialBackoff::with_symmetric_jitter(milliseconds(-1), 0.5, rng),
        std::invalid_argument);
    EXPECT_TRUE(rng == original_rng);
}

TEST(ExponentialBackoffTest, IndependentJitterPreservesZeroFastPaths) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;
    std::mt19937 rng(123);
    const auto original_rng = rng;

    EXPECT_EQ(ExponentialBackoff::with_symmetric_jitter(
                  milliseconds::max(), 0.0, rng),
        milliseconds::max());
    EXPECT_EQ(ExponentialBackoff::with_symmetric_jitter(
                  milliseconds::zero(), 1.0, rng),
        milliseconds::zero());
    EXPECT_TRUE(rng == original_rng);
}

TEST(ExponentialBackoffTest, IndependentJitterHandlesExtremeDurations) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;
    const auto max_delay = milliseconds::max();
    // 2 的整数次幂可精确表示，取分布下界时结果正好减半。
    const auto large_delay = max_delay / 2 + milliseconds(1);
    FixedJitterEngine low{FixedJitterEngine::min()};
    FixedJitterEngine high{FixedJitterEngine::max() - 1};

    EXPECT_EQ(ExponentialBackoff::with_symmetric_jitter(large_delay, 0.5, low),
        large_delay / 2);
    EXPECT_EQ(ExponentialBackoff::with_symmetric_jitter(max_delay, 1.0, high),
        max_delay);

    // 正比例也可能得到恰好为 1 的倍率。最大计数转成 double 仍可能越界。
    const double tiny_ratio = std::numeric_limits<double>::epsilon() / 4;
    EXPECT_EQ(
        ExponentialBackoff::with_symmetric_jitter(max_delay, tiny_ratio, low),
        max_delay);
}

TEST(ExponentialBackoffTest, IndependentJitterRoundsToNonnegativeMilliseconds) {
    using mental1104::ExponentialBackoff;
    using std::chrono::milliseconds;
    FixedJitterEngine low{FixedJitterEngine::min()};

    EXPECT_EQ(
        ExponentialBackoff::with_symmetric_jitter(milliseconds(3), 1.0, low),
        milliseconds::zero());
    EXPECT_EQ(
        ExponentialBackoff::with_symmetric_jitter(milliseconds(3), 0.5, low),
        milliseconds(2));
}

TEST(ExponentialBackoffTest, SymmetricJitterAdvancesBaseOnceOnSuccess) {
    using std::chrono::milliseconds;
    FixedJitterEngine low{FixedJitterEngine::min()};
    FixedJitterEngine high{FixedJitterEngine::max() - 1};
    mental1104::ExponentialBackoff backoff(10, 30);

    EXPECT_EQ(backoff.next(0.5, low), milliseconds(5));
    EXPECT_EQ(backoff.next(), milliseconds(20));
    EXPECT_EQ(backoff.next(1.0, high), milliseconds(60));
    EXPECT_EQ(backoff.next(), milliseconds(30));
}
