#pragma once
// walkthrough: done

#include <boost/multiprecision/mpfr.hpp>
#include <string>

/// 保留公开的 Boost/MPFR 数值类型，库与消费方必须采用兼容配置。
typedef boost::multiprecision::number<
    boost::multiprecision::mpfr_float_backend<0>, boost::multiprecision::et_off>
    high_precision;

/// 高精度计算器基类；保存精度，具体算法与格式化由已编译实现提供。
class InfiniteDecimalCalculator {
protected:
    int decimal_precision;  // 用户输入的十进制精度。
    int binary_precision;   // 沿用既有换算得到的 MPFR 精度参数。

public:
    explicit InfiniteDecimalCalculator(int precision);

    virtual high_precision operator()() const = 0;

    std::string to_string() const;

    std::string getDecimalSubstring(int start, int length) const;

    virtual ~InfiniteDecimalCalculator() = default;  // GCOVR_EXCL_LINE
};

/// 通过阶乘级数计算自然常数 e。
class ECalculator : public InfiniteDecimalCalculator {
public:
    using InfiniteDecimalCalculator::InfiniteDecimalCalculator;

    high_precision operator()() const override;
};

/// 从 1 开始计算 cos 不动点。
class FixedPointCalculator : public InfiniteDecimalCalculator {
public:
    using InfiniteDecimalCalculator::InfiniteDecimalCalculator;

    high_precision operator()() const override;
};

/// 使用高斯-莱格朗日算法计算圆周率。
class PiCalculator : public InfiniteDecimalCalculator {
public:
    using InfiniteDecimalCalculator::InfiniteDecimalCalculator;

    high_precision operator()() const override;
};
