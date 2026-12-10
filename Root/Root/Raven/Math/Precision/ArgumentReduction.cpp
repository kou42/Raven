#include "Raven/Math/Precision/ArgumentReduction.h"
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
namespace Raven::math
{
namespace
{
// 2/π の2進展開の小数部を上位から 64 ビットずつ並べた表です（mpmath で 2000 ビット精度で計算）。先頭は 0xA2F9836E4E441529 です。
// double の最大指数 1023 に対して、必要な位置（最大で小数第 1227 ビット付近）+ 256 ビットを含む 22 語（1408 ビット）を持ちます。
constexpr std::uint64_t TwoOverPiBits[] = {
    0xA2F9836E4E441529ULL, 0xFC2757D1F534DDC0ULL, 0xDB6295993C439041ULL, 0xFE5163ABDEBBC561ULL, 0xB7246E3A424DD2E0ULL, 0x06492EEA09D1921CULL,
    0xFE1DEB1CB129A73EULL, 0xE88235F52EBB4484ULL, 0xE99C7026B45F7E41ULL, 0x3991D639835339F4ULL, 0x9C845F8BBDF9283BULL, 0x1FF897FFDE05980FULL,
    0xEF2F118B5A0A6D1FULL, 0x6D367ECF27CB09B7ULL, 0x4F463F669E5FEA2DULL, 0x7527BAC7EBE5F17BULL, 0x3D0739F78A5292EAULL, 0x6BFB5FB11F8D5D08ULL,
    0x56033046FC7B6BABULL, 0xF0CFBC209AF4361DULL, 0xA9E391615EE61B08ULL, 0x6599855F14A06840ULL,
};
constexpr int TwoOverPiBitCount = static_cast<int>(sizeof(TwoOverPiBits) / sizeof(TwoOverPiBits[0])) * 64;

// 2/π の小数第 index ビット（1 始まり。index <= 0 は 2/π < 1 なので 0）です。
std::uint64_t GetTwoOverPiBit(int index)
{
    if (index <= 0 || index > TwoOverPiBitCount)
    {
        return 0;
    }
    const int position = index - 1;
    return (TwoOverPiBits[position / 64] >> (63 - position % 64)) & 1u;
}

// 小数第 start ビットから 64 ビットを1語にまとめます（上位ビットが start）。
std::uint64_t GetTwoOverPiWord(int start)
{
    std::uint64_t word = 0;
    for (int i = 0; i < 64; ++i)
    {
        word = (word << 1) | GetTwoOverPiBit(start + i);
    }
    return word;
}

struct UnsignedProduct128
{
    std::uint64_t m_High = 0;
    std::uint64_t m_Low = 0;
};

// 64×64→128 ビットの符号なし積です。MSVC に __int128 がないため、32 ビットずつに分けて計算します。
UnsignedProduct128 MultiplyUnsigned64(std::uint64_t a, std::uint64_t b)
{
    const std::uint64_t aLow = a & 0xFFFFFFFFu;
    const std::uint64_t aHigh = a >> 32;
    const std::uint64_t bLow = b & 0xFFFFFFFFu;
    const std::uint64_t bHigh = b >> 32;
    const std::uint64_t lowLow = aLow * bLow;
    const std::uint64_t lowHigh = aLow * bHigh;
    const std::uint64_t highLow = aHigh * bLow;
    const std::uint64_t highHigh = aHigh * bHigh;
    const std::uint64_t middle = (lowLow >> 32) + (lowHigh & 0xFFFFFFFFu) + (highLow & 0xFFFFFFFFu);
    UnsignedProduct128 result;
    result.m_Low = (middle << 32) | (lowLow & 0xFFFFFFFFu);
    result.m_High = highHigh + (lowHigh >> 32) + (highLow >> 32) + (middle >> 32);
    return result;
}

// 64 ビット語を誤差なく double-word にします（上位 53 ビットと下位 11 ビットに分けて変換し、合計します）。
DoubleDouble WordToDoubleWord(std::uint64_t word, int exponent)
{
    const double high = std::ldexp(static_cast<double>(word >> 11), exponent + 11);
    const double low = std::ldexp(static_cast<double>(word & 0x7FFu), exponent);
    return DoubleDouble::FromSum(high, low);
}

ReducedArgument MakeInvalid()
{
    ReducedArgument result;
    result.m_Remainder = DoubleDouble{std::numeric_limits<double>::quiet_NaN(), 0.0};
    return result;
}
}

ReducedArgument ReduceArgumentCodyWaite(double x) noexcept
{
    if ((std::abs(x) <= CodyWaiteReductionMaxInput) == false)
    {
        return MakeInvalid();
    }
    // fdlibm（e_rem_pio2.c）の定数です。PiOver2Part1 は上位 33 ビットで、|k| < 2^20 なら k·PiOver2Part1 は厳密です。
    constexpr double PiOver2Part1 = 1.57079632673412561417e+00;
    constexpr double PiOver2Part2 = 6.07710050630396597660e-11;
    constexpr double PiOver2Part3 = 2.02226624879595063154e-21;
    const double k = std::nearbyint(x * (2.0 / 3.14159265358979323846));
    // x - k·Part1 は k·Part1 が厳密で、x と k·Part1 が近い（比が 2 以内）ため Sterbenz の補題により厳密です。
    const double first = x - k * PiOver2Part1;
    // 2段目以降は積の誤差も TwoProduct で拾い、double-word で引き算します。
    const ErrorFreeResult<double> second = TwoProduct(k, PiOver2Part2);
    DoubleDouble remainder = DoubleDouble::FromValue(first) - DoubleDouble{second.m_Value, second.m_Error};
    remainder = remainder - k * PiOver2Part3;
    ReducedArgument result;
    result.m_Quadrant = static_cast<int>(static_cast<long long>(k) & 3);
    result.m_Remainder = remainder;
    return result;
}

ReducedArgument ReduceArgumentPayneHanek(double x) noexcept
{
    if (std::isfinite(x) == false)
    {
        return MakeInvalid();
    }
    // |x| <= π/4 は還元不要です（r = x、k = 0）。指数が小さすぎると下の 256 ビットの窓に 2/π の有効ビットが入らないため、ここで返します。
    if (std::abs(x) <= 0.78539816339744828)
    {
        ReducedArgument small;
        small.m_Remainder = DoubleDouble::FromValue(x);
        return small;
    }
    const bool isNegative = std::signbit(x);
    // |x| = m·2^E、m は 53 ビット以下の整数です（非正規化数では指数部が 0 で暗黙の 1 がありません）。
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(std::abs(x));
    const int biasedExponent = static_cast<int>(bits >> 52);
    std::uint64_t mantissa = bits & ((std::uint64_t(1) << 52) - 1);
    int exponent = 0;
    if (biasedExponent == 0)
    {
        exponent = -1074;
    }
    else
    {
        mantissa |= std::uint64_t(1) << 52;
        exponent = biasedExponent - 1075;
    }
    // x·2/π = Σ_i m·b_i·2^(E - i)（b_i は 2/π の小数第 i ビット）。E - i >= 2 の項は 4 の倍数なので mod 4 では不要です。
    // そこで i = E - 1 から 256 ビットの窓 W を取り出すと、x·2/π mod 4 ≈ m·W / 2^254 になります（窓より後ろの切り捨て誤差は m·2^-255 未満）。
    const int start = exponent - 1;
    std::uint64_t window[4];
    for (int i = 0; i < 4; ++i)
    {
        window[i] = GetTwoOverPiWord(start + i * 64);
    }
    // P = m·W（m < 2^53、W < 2^256 なので 320 ビット）を 64 ビット語 5 つで計算します。product[0] が最上位です。
    std::uint64_t product[5] = {};
    std::uint64_t carry = 0;
    for (int i = 3; i >= 0; --i)
    {
        const UnsignedProduct128 partial = MultiplyUnsigned64(mantissa, window[i]);
        const std::uint64_t low = partial.m_Low + carry;
        const std::uint64_t carryOut = (low < carry) ? 1u : 0u;
        product[i + 1] = low;
        carry = partial.m_High + carryOut;
    }
    product[0] = carry;
    // ビット 254, 255（product[1] の上位 2 ビット）が x·2/π mod 4 の整数部、それより下の 254 ビットが小数部です。
    int quadrant = static_cast<int>(product[1] >> 62);
    std::uint64_t fraction[4] = {product[1] & 0x3FFFFFFFFFFFFFFFULL, product[2], product[3], product[4]};
    // 小数部が 1/2 以上なら k を 1 増やし、小数部を f - 1（負）にして |r| <= π/4 にします。
    bool isFractionNegative = false;
    if ((fraction[0] >> 61) != 0)
    {
        quadrant = (quadrant + 1) & 3;
        isFractionNegative = true;
        // 254 ビットの 2 の補数で 2^254 - f を計算します（全語を反転して 1 を足し、最上位語を 62 ビットに切ります）。
        std::uint64_t addCarry = 1;
        for (int i = 3; i >= 0; --i)
        {
            const std::uint64_t inverted = ~fraction[i];
            fraction[i] = inverted + addCarry;
            addCarry = (fraction[i] < addCarry) ? 1u : 0u;
        }
        fraction[0] &= 0x3FFFFFFFFFFFFFFFULL;
    }
    // 小数部（単位は π/2）を double-word にします。各語は正の値なので桁落ちせず、小数部が小さくても相対精度が保たれます。
    DoubleDouble value{};
    for (int i = 0; i < 4; ++i)
    {
        value = value + WordToDoubleWord(fraction[i], -254 + (3 - i) * 64);
    }
    DoubleDouble remainder = value * DoubleWordHalfPi<double>();
    if (isFractionNegative == true)
    {
        remainder = -remainder;
    }
    ReducedArgument result;
    result.m_Quadrant = quadrant;
    result.m_Remainder = remainder;
    if (isNegative == true)
    {
        // sin(-x) の還元: -x = -k·π/2 - r なので、象限は -k mod 4、余りは -r です。
        result.m_Quadrant = (4 - quadrant) & 3;
        result.m_Remainder = -remainder;
    }
    return result;
}

ReducedArgument ReduceArgument(double x) noexcept
{
    if (std::abs(x) <= CodyWaiteReductionMaxInput)
    {
        return ReduceArgumentCodyWaite(x);
    }
    return ReduceArgumentPayneHanek(x);
}
}
