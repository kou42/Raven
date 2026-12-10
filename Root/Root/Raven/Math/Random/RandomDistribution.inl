#pragma once
#include "Raven/Math/MathConstants.h"
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>
namespace Raven::math
{
template<std::floating_point T, RandomEngine E>
T Random01(E& engine)
{
    if constexpr (std::numeric_limits<T>::digits <= 24)
    {
        // float: 上位24bitを仮数として使い、2^-24 倍します。結果は 1 未満で厳密に表現できます。
        return static_cast<T>(engine.NextUInt32() >> 8) * static_cast<T>(0x1.0p-24);
    }
    else
    {
        // double / long double: 上位53bitを使います。long double でも double と同じ値になり、プラットフォーム差をなくします。
        return static_cast<T>(static_cast<double>(engine.NextUInt64() >> 11) * 0x1.0p-53);
    }
}

template<std::floating_point T, RandomEngine E>
T RandomRange(E& engine, T minValue, T maxValue)
{
    const T u = Random01<T>(engine);
    if (minValue == maxValue)
    {
        return minValue;
    }
    const T value = minValue + (maxValue - minValue) * u;
    if (minValue < maxValue && value >= maxValue)
    {
        return std::nextafter(maxValue, minValue);
    }
    if (minValue > maxValue && value <= maxValue)
    {
        return std::nextafter(maxValue, minValue);
    }
    return value;
}

template<std::integral TValue, RandomEngine E>
requires (std::same_as<TValue, bool> == false)
TValue RandomRangeInt(E& engine, TValue minValue, TValue maxValue)
{
    using Unsigned = std::make_unsigned_t<TValue>;
    if (minValue > maxValue)
    {
        std::swap(minValue, maxValue);
    }
    // 区間幅は符号なしで計算します（符号付きの差は overflow し得るため）。
    const std::uint64_t span = static_cast<std::uint64_t>(static_cast<Unsigned>(static_cast<Unsigned>(maxValue) - static_cast<Unsigned>(minValue)));
    if (span == std::numeric_limits<std::uint64_t>::max())
    {
        // 64bit 全域です。エンジンの出力をそのまま使えます。
        return static_cast<TValue>(engine.NextUInt64());
    }
    const std::uint64_t range = span + 1;
    // 2^64 mod range 個の値を捨てると、残りが range の倍数個になり剰余が等確率になります（pcg32_boundedrand_r と同じ考え方）。
    const std::uint64_t threshold = (std::uint64_t{0} - range) % range;
    while (true)
    {
        const std::uint64_t r = engine.NextUInt64();
        if (r >= threshold)
        {
            const Unsigned offset = static_cast<Unsigned>(r % range);
            return static_cast<TValue>(static_cast<Unsigned>(static_cast<Unsigned>(minValue) + offset));
        }
    }
}

template<std::floating_point T, RandomEngine E>
T SampleUniform(E& engine, T a, T b)
{
    return RandomRange(engine, a, b);
}

template<std::floating_point T, RandomEngine E>
T SampleNormal(E& engine, T mean, T stddev)
{
    // 消費数を固定するため、引数検査より前に乱数を2個取り出します。
    const T u1 = Random01<T>(engine);
    const T u2 = Random01<T>(engine);
    if (std::isfinite(mean) == false || std::isfinite(stddev) == false || stddev < 0)
    {
        return NaNV<T>;
    }
    // 1 - u1 ∈ (0, 1] とし、log(0) を避けます。
    const T radius = std::sqrt(T(-2) * std::log(T(1) - u1));
    return mean + stddev * radius * std::cos(TwoPiV<T> * u2);
}

template<std::floating_point T, RandomEngine E>
T SampleExponential(E& engine, T rate)
{
    const T u = Random01<T>(engine);
    if (std::isfinite(rate) == false || rate <= 0)
    {
        return NaNV<T>;
    }
    return -std::log1p(-u) / rate;
}

template<std::floating_point T, RandomEngine E>
bool SampleBernoulli(E& engine, T p)
{
    const T u = Random01<T>(engine);
    // p >= 1 なら u < 1 のため必ず true、p <= 0 なら必ず false です。NaN との比較は false です。
    return u < p;
}

template<std::floating_point T, RandomEngine E>
std::uint64_t SampleBinomial(E& engine, std::uint64_t n, T p)
{
    if (std::isfinite(p) == false || p < 0 || p > 1 || n == 0)
    {
        return 0;
    }
    if (p == 0)
    {
        return 0;
    }
    if (p == 1)
    {
        return n;
    }
    // p > 1/2 では失敗回数を数えて n から引きます。反復回数を n·min(p, 1-p) に抑えるためです。
    const bool isFlipped = p > T(0.5);
    const double probability = static_cast<double>(isFlipped == true ? T(1) - p : p);
    const double logFailure = std::log1p(-probability);
    std::uint64_t successes = 0;
    double trials = 0;
    while (true)
    {
        // 次の成功までの試行回数 G（1以上）は幾何分布 P(G = k) = (1-p)^(k-1)·p に従い、
        // u ∈ (0, 1] から逆関数法で floor(log(u)/log(1-p)) + 1 と生成できます。
        const double u = 1.0 - Random01<double>(engine);
        trials += std::floor(std::log(u) / logFailure) + 1.0;
        if (trials > static_cast<double>(n))
        {
            break;
        }
        ++successes;
    }
    return isFlipped == true ? n - successes : successes;
}

template<std::floating_point T, RandomEngine E>
std::uint64_t SamplePoisson(E& engine, T lambda)
{
    if (std::isfinite(lambda) == false || lambda <= 0)
    {
        return 0;
    }
    const double mean = static_cast<double>(lambda);
    if (mean < 10.0)
    {
        // Knuth の乗算法: 一様乱数の積が exp(-λ) を下回るまでの個数 - 1 がポアソン分布に従います。
        const double limit = std::exp(-mean);
        std::uint64_t count = 0;
        double product = 1.0 - Random01<double>(engine);
        while (product > limit)
        {
            ++count;
            product *= 1.0 - Random01<double>(engine);
        }
        return count;
    }
    // PTRS（Hörmann, "The transformed rejection method for generating Poisson random variables", 1993）。
    // 定数は論文の推奨値です。us >= 0.07 かつ v <= vr の領域は受理が確定する高速経路です。
    const double sqrtMean = std::sqrt(mean);
    const double logMean = std::log(mean);
    const double b = 0.931 + 2.53 * sqrtMean;
    const double a = -0.059 + 0.02483 * b;
    const double inverseAlpha = 1.1239 + 1.1328 / (b - 3.4);
    const double vr = 0.9277 - 3.6224 / (b - 2.0);
    while (true)
    {
        const double u = Random01<double>(engine) - 0.5;
        const double v = Random01<double>(engine);
        const double us = 0.5 - std::abs(u);
        const double k = std::floor((2.0 * a / us + b) * u + mean + 0.43);
        if (us >= 0.07 && v <= vr)
        {
            return static_cast<std::uint64_t>(k);
        }
        if (k < 0.0 || (us < 0.013 && v > us))
        {
            continue;
        }
        // 受理判定: log(v·α/(a/us² + b)) <= -λ + k·log λ - log k!
        // std::lgamma は POSIX 実装でグローバル変数 signgam を書き換えるため、厳密には複数スレッドからの同時呼び出しでデータ競合になり得ます。
        if (std::log(v) + std::log(inverseAlpha) - std::log(a / (us * us) + b) <= -mean + k * logMean - std::lgamma(k + 1.0))
        {
            return static_cast<std::uint64_t>(k);
        }
    }
}
}
