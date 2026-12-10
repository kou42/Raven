#pragma once
#include <bit>
namespace Raven::math
{
namespace detail
{
// 2^64 / (2π) の切り捨て値です（mpmath で計算）。角度 [rad] を 1 周 = 2^32 の位相に変換するのに使います。
inline constexpr std::uint64_t InvTwoPiQ64 = 2935890503282001226ull;
// 2π·2^60 の最近接値です。位相を角度に戻すのに使います。
inline constexpr std::uint64_t TwoPiQ60 = 7244019458077122842ull;
// sin(π/2·t)/t ≈ P(t²)、t ∈ [0, 1] の最良近似（5 次、近似誤差 2.7e-11）の係数を 2^30 倍して丸めた値です（Raven::math::RemezPolynomial で生成）。
inline constexpr std::int64_t SinQuarterCoefficientsQ30[] = {1686629713, -693598666, 85569282, -5026892, 172072, -3685};
// atan(2^-i) / (2π)·2^40 の最近接値です（CORDIC の回転角、1 周 = 2^40、mpmath で計算）。
inline constexpr std::int64_t CordicAnglesQ40[] = {
    137438953472, 81134951838, 42869480287, 21761217566, 10922836750, 5466743129, 2734038620, 1367102738, 683561799, 341782203,
    170891265, 85445653, 42722829, 21361415, 10680707, 5340354, 2670177, 1335088, 667544, 333772,
    166886, 83443, 41722, 20861, 10430, 5215, 2608, 1304, 652, 326,
    163, 81, 41, 20, 10, 5, 3, 1, 1, 0,
};
inline constexpr int Q30 = 30;
inline constexpr std::int64_t OneQ30 = std::int64_t(1) << Q30;

// (value + 2^(shift-1)) >> shift（算術シフト）。中間値は +∞ 方向へ丸めます。
constexpr std::int64_t RoundShiftRight(std::int64_t value, int shift) noexcept
{
    return (value + (std::int64_t(1) << (shift - 1))) >> shift;
}

// 角度の raw 値を 1 周 = 2^32 の位相（mod 2^32）へ最近接で変換します。
template<int FractionBits>
constexpr std::uint32_t AngleToPhase(std::int64_t raw) noexcept
{
    const bool isNegative = raw < 0;
    const std::uint64_t magnitude = isNegative == true ? std::uint64_t(0) - static_cast<std::uint64_t>(raw) : static_cast<std::uint64_t>(raw);
    UInt128 product = MultiplyUInt64(magnitude, InvTwoPiQ64);
    product = Add(product, ShiftLeft(UInt128{0, 1}, FractionBits + 31));
    const std::uint32_t phase = static_cast<std::uint32_t>(ShiftRight(product, FractionBits + 32).m_Low);
    return isNegative == true ? static_cast<std::uint32_t>(0u - phase) : phase;
}

// 位相 t ∈ [0, 2^30]（四分円内の割合、Q30）に対する sin(π/2·t) を Q30 で返します。
constexpr std::int64_t SinQuarterQ30(std::int64_t t) noexcept
{
    const std::int64_t u = RoundShiftRight(t * t, Q30);
    constexpr std::size_t Count = sizeof(SinQuarterCoefficientsQ30) / sizeof(SinQuarterCoefficientsQ30[0]);
    std::int64_t p = SinQuarterCoefficientsQ30[Count - 1];
    for (std::size_t i = Count - 1; i > 0; --i)
    {
        p = RoundShiftRight(p * u, Q30) + SinQuarterCoefficientsQ30[i - 1];
    }
    return RoundShiftRight(p * t, Q30);
}

// 1 周 = 2^32 の位相に対する sin を Q30 で返します。
constexpr std::int64_t SinPhaseQ30(std::uint32_t phase) noexcept
{
    const std::uint32_t quadrant = phase >> 30;
    std::int64_t t = static_cast<std::int64_t>(phase & 0x3FFFFFFFu);
    // 第2・第4象限は sin(π/2·(2 - t)) = sin(π/2·(1 - t) + π/2) の対称性から、t を 1 - t に置き換えます。
    if ((quadrant & 1u) != 0)
    {
        t = OneQ30 - t;
    }
    const std::int64_t value = SinQuarterQ30(t);
    return quadrant >= 2 ? -value : value;
}

// Q30 の値を FractionBits の raw 値へ変換します。
template<std::signed_integral TStorage, int FractionBits>
constexpr TStorage Q30ToRaw(std::int64_t value) noexcept
{
    if constexpr (FractionBits <= Q30)
    {
        if constexpr (FractionBits == Q30)
        {
            return static_cast<TStorage>(value);
        }
        else
        {
            return static_cast<TStorage>(RoundShiftRight(value, Q30 - FractionBits));
        }
    }
    else
    {
        return static_cast<TStorage>(value * (std::int64_t(1) << (FractionBits - Q30)));
    }
}
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedSinCosResult<TStorage, FractionBits> DeterministicSinCos(FixedPoint<TStorage, FractionBits> angle) noexcept
{
    static_assert(FractionBits <= 32, "DeterministicSinCos supports FractionBits <= 32.");
    using Fixed = FixedPoint<TStorage, FractionBits>;
    const std::uint32_t phase = detail::AngleToPhase<FractionBits>(static_cast<std::int64_t>(angle.m_Raw));
    // cos(θ) = sin(θ + π/2)、位相では 2^30 を足すことに相当します（2^32 で折り返し）。
    const std::uint32_t cosPhase = phase + (std::uint32_t(1) << 30);
    FixedSinCosResult<TStorage, FractionBits> result;
    result.m_Sin = Fixed::FromRaw(detail::Q30ToRaw<TStorage, FractionBits>(detail::SinPhaseQ30(phase)));
    result.m_Cos = Fixed::FromRaw(detail::Q30ToRaw<TStorage, FractionBits>(detail::SinPhaseQ30(cosPhase)));
    return result;
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> DeterministicSin(FixedPoint<TStorage, FractionBits> angle) noexcept
{
    return DeterministicSinCos(angle).m_Sin;
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> DeterministicCos(FixedPoint<TStorage, FractionBits> angle) noexcept
{
    return DeterministicSinCos(angle).m_Cos;
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> DeterministicAtan2(FixedPoint<TStorage, FractionBits> y, FixedPoint<TStorage, FractionBits> x) noexcept
{
    static_assert(FractionBits <= 32, "DeterministicAtan2 supports FractionBits <= 32.");
    using Fixed = FixedPoint<TStorage, FractionBits>;
    if (x.m_Raw == 0 && y.m_Raw == 0)
    {
        return Fixed{};
    }
    // 大きい方の絶対値が [2^39, 2^40) に入るよう両方を同じ量だけシフトします（角度は比だけで決まるため）。
    // CORDIC の利得（約 1.647）と √2 を掛けても 2^42 未満で、int64 に十分な余裕があります。
    constexpr int NormalizedBits = 40;
    std::int64_t vx = static_cast<std::int64_t>(x.m_Raw);
    std::int64_t vy = static_cast<std::int64_t>(y.m_Raw);
    const std::uint64_t magnitudeX = detail::Magnitude(x.m_Raw);
    const std::uint64_t magnitudeY = detail::Magnitude(y.m_Raw);
    const int width = static_cast<int>(std::bit_width(magnitudeX > magnitudeY ? magnitudeX : magnitudeY));
    if (width > NormalizedBits)
    {
        // 負の値の右シフトは算術シフト（切り捨て）です。精度は 2^-40 程度の相対誤差に収まります。
        vx >>= (width - NormalizedBits);
        vy >>= (width - NormalizedBits);
    }
    else
    {
        vx *= std::int64_t(1) << (NormalizedBits - width);
        vy *= std::int64_t(1) << (NormalizedBits - width);
    }
    // 角度は 1 周 = 2^40 の単位で積算します。x < 0 の場合は π 回転させてから CORDIC の収束範囲（±約 99.9°）に入れます。
    std::int64_t angle = 0;
    if (vx < 0)
    {
        vx = -vx;
        vy = -vy;
        angle = y.m_Raw >= 0 ? (std::int64_t(1) << 39) : -(std::int64_t(1) << 39);
    }
    constexpr int IterationCount = static_cast<int>(sizeof(detail::CordicAnglesQ40) / sizeof(detail::CordicAnglesQ40[0]));
    for (int i = 0; i < IterationCount; ++i)
    {
        const std::int64_t shiftedX = vx >> i;
        const std::int64_t shiftedY = vy >> i;
        if (vy > 0)
        {
            vx += shiftedY;
            vy -= shiftedX;
            angle += detail::CordicAnglesQ40[i];
        }
        else
        {
            vx -= shiftedY;
            vy += shiftedX;
            angle -= detail::CordicAnglesQ40[i];
        }
    }
    // 角度 [rad] の raw = angle·2π·2^F / 2^40 = angle·TwoPiQ60 / 2^(100 - F) を最近接で丸めます。
    const bool isNegative = angle < 0;
    const std::uint64_t magnitude = isNegative == true ? std::uint64_t(0) - static_cast<std::uint64_t>(angle) : static_cast<std::uint64_t>(angle);
    detail::UInt128 product = detail::MultiplyUInt64(magnitude, detail::TwoPiQ60);
    product = detail::Add(product, detail::ShiftLeft(detail::UInt128{0, 1}, 99 - FractionBits));
    const std::uint64_t raw = detail::ShiftRight(product, 100 - FractionBits).m_Low;
    return Fixed::FromRaw(detail::FromMagnitude<TStorage>(raw, isNegative));
}
}
