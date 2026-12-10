#pragma once
#include <limits>
namespace Raven::math
{
namespace detail
{
constexpr UInt128 MultiplyUInt64(std::uint64_t a, std::uint64_t b) noexcept
{
    // 32 ビットずつに分けた部分積を足し合わせます（各部分積は 64 ビットに収まります）。
    const std::uint64_t aLow = a & 0xFFFFFFFFu;
    const std::uint64_t aHigh = a >> 32;
    const std::uint64_t bLow = b & 0xFFFFFFFFu;
    const std::uint64_t bHigh = b >> 32;
    const std::uint64_t lowLow = aLow * bLow;
    const std::uint64_t lowHigh = aLow * bHigh;
    const std::uint64_t highLow = aHigh * bLow;
    const std::uint64_t highHigh = aHigh * bHigh;
    const std::uint64_t middle = (lowLow >> 32) + (lowHigh & 0xFFFFFFFFu) + (highLow & 0xFFFFFFFFu);
    UInt128 result;
    result.m_Low = (middle << 32) | (lowLow & 0xFFFFFFFFu);
    result.m_High = highHigh + (lowHigh >> 32) + (highLow >> 32) + (middle >> 32);
    return result;
}

constexpr UInt128 ShiftLeft(UInt128 value, int count) noexcept
{
    if (count <= 0)
    {
        return value;
    }
    if (count >= 128)
    {
        return UInt128{};
    }
    if (count >= 64)
    {
        return UInt128{value.m_Low << (count - 64), 0};
    }
    return UInt128{(value.m_High << count) | (value.m_Low >> (64 - count)), value.m_Low << count};
}

constexpr UInt128 ShiftRight(UInt128 value, int count) noexcept
{
    if (count <= 0)
    {
        return value;
    }
    if (count >= 128)
    {
        return UInt128{};
    }
    if (count >= 64)
    {
        return UInt128{0, value.m_High >> (count - 64)};
    }
    return UInt128{value.m_High >> count, (value.m_Low >> count) | (value.m_High << (64 - count))};
}

constexpr UInt128 Add(UInt128 a, UInt128 b) noexcept
{
    const std::uint64_t low = a.m_Low + b.m_Low;
    const std::uint64_t carry = low < a.m_Low ? 1u : 0u;
    return UInt128{a.m_High + b.m_High + carry, low};
}

constexpr bool IsLess(UInt128 a, UInt128 b) noexcept
{
    return a.m_High < b.m_High || (a.m_High == b.m_High && a.m_Low < b.m_Low);
}

constexpr UInt128Division DivideUInt128(UInt128 dividend, std::uint64_t divisor) noexcept
{
    // 上位ビットから 1 ビットずつ余りに下ろして引けるか判定する筆算です。余りは divisor 未満なので、
    // 1 ビット左シフトした値は 65 ビットになり得ます。その場合（あふれたビットが 1）は必ず引けます。
    UInt128Division result;
    std::uint64_t remainder = 0;
    for (int bit = 127; bit >= 0; --bit)
    {
        const std::uint64_t word = bit >= 64 ? dividend.m_High : dividend.m_Low;
        const std::uint64_t nextBit = (word >> (bit % 64)) & 1u;
        const bool hasOverflow = (remainder >> 63) != 0;
        remainder = (remainder << 1) | nextBit;
        if (hasOverflow == true || remainder >= divisor)
        {
            remainder -= divisor;
            if (bit >= 64)
            {
                result.m_Quotient.m_High |= std::uint64_t(1) << (bit - 64);
            }
            else
            {
                result.m_Quotient.m_Low |= std::uint64_t(1) << bit;
            }
        }
    }
    result.m_Remainder = remainder;
    return result;
}

constexpr std::uint64_t SqrtUInt128(UInt128 value) noexcept
{
    // 上位ビットから順に、立てても 2 乗が value を超えないビットを立てていきます。
    std::uint64_t result = 0;
    for (int bit = 63; bit >= 0; --bit)
    {
        const std::uint64_t candidate = result | (std::uint64_t(1) << bit);
        if (IsLess(value, MultiplyUInt64(candidate, candidate)) == false)
        {
            result = candidate;
        }
    }
    return result;
}

// 符号付き整数の絶対値を、最小値でもあふれない符号なし整数で返します。
template<std::signed_integral TStorage>
constexpr std::uint64_t Magnitude(TStorage value) noexcept
{
    const std::uint64_t bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
    return value < 0 ? std::uint64_t(0) - bits : bits;
}

// 符号と絶対値（下位ビット）から 2 の補数の値を作ります（範囲外は折り返し）。
template<std::signed_integral TStorage>
constexpr TStorage FromMagnitude(std::uint64_t magnitude, bool isNegative) noexcept
{
    using Unsigned = std::make_unsigned_t<TStorage>;
    const Unsigned bits = static_cast<Unsigned>(magnitude);
    return static_cast<TStorage>(isNegative == true ? static_cast<Unsigned>(Unsigned(0) - bits) : bits);
}
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> FixedPoint<TStorage, FractionBits>::FromRaw(TStorage raw) noexcept
{
    return FixedPoint{raw};
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> FixedPoint<TStorage, FractionBits>::FromInt(TStorage value) noexcept
{
    using Unsigned = std::make_unsigned_t<TStorage>;
    return FixedPoint{static_cast<TStorage>(static_cast<Unsigned>(value) << FractionBits)};
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> FixedPoint<TStorage, FractionBits>::FromDouble(double value) noexcept
{
    // 2^FractionBits を掛ける操作は指数の加算なので誤差がありません。
    const double scaled = value * static_cast<double>(std::uint64_t(1) << FractionBits);
    if (scaled != scaled)
    {
        return FixedPoint{};
    }
    // TStorage の範囲は ±2^(bits-1) です。境界の比較は 2 の冪で行うため誤差がありません。
    constexpr double Limit = static_cast<double>(std::uint64_t(1) << (sizeof(TStorage) * 8 - 2)) * 2.0;
    if (scaled >= Limit)
    {
        return Max();
    }
    if (scaled < -Limit)
    {
        return Min();
    }
    const std::int64_t truncated = static_cast<std::int64_t>(scaled);
    // scaled - truncated は |scaled| < 2^63 の範囲で誤差なく計算できます（両者の上位ビットが一致するため）。
    const double fraction = scaled - static_cast<double>(truncated);
    std::int64_t rounded = truncated;
    if (fraction >= 0.5)
    {
        ++rounded;
    }
    else if (fraction <= -0.5)
    {
        --rounded;
    }
    return FixedPoint{static_cast<TStorage>(rounded)};
}

template<std::signed_integral TStorage, int FractionBits>
constexpr double FixedPoint<TStorage, FractionBits>::ToDouble() const noexcept
{
    return static_cast<double>(m_Raw) / static_cast<double>(std::uint64_t(1) << FractionBits);
}

template<std::signed_integral TStorage, int FractionBits>
constexpr TStorage FixedPoint<TStorage, FractionBits>::FloorToInt() const noexcept
{
    // C++20 以降、負の値の右シフトは算術シフト（負の無限大方向への切り捨て）と規定されています。
    return static_cast<TStorage>(m_Raw >> FractionBits);
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> FixedPoint<TStorage, FractionBits>::Max() noexcept
{
    return FixedPoint{std::numeric_limits<TStorage>::max()};
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> FixedPoint<TStorage, FractionBits>::Min() noexcept
{
    return FixedPoint{std::numeric_limits<TStorage>::min()};
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> operator+(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept
{
    using Unsigned = std::make_unsigned_t<TStorage>;
    return FixedPoint<TStorage, FractionBits>::FromRaw(static_cast<TStorage>(static_cast<Unsigned>(static_cast<Unsigned>(a.m_Raw) + static_cast<Unsigned>(b.m_Raw))));
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> operator-(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept
{
    using Unsigned = std::make_unsigned_t<TStorage>;
    return FixedPoint<TStorage, FractionBits>::FromRaw(static_cast<TStorage>(static_cast<Unsigned>(static_cast<Unsigned>(a.m_Raw) - static_cast<Unsigned>(b.m_Raw))));
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> operator-(FixedPoint<TStorage, FractionBits> a) noexcept
{
    return FixedPoint<TStorage, FractionBits>{} - a;
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> operator*(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept
{
    // 絶対値の 128 ビット積に 2^(F-1) を足してから F ビット右シフトし（中間は 0 から遠い方へ丸め）、最後に符号を付けます。
    const bool isNegative = (a.m_Raw < 0) != (b.m_Raw < 0);
    detail::UInt128 product = detail::MultiplyUInt64(detail::Magnitude(a.m_Raw), detail::Magnitude(b.m_Raw));
    product = detail::Add(product, detail::UInt128{0, std::uint64_t(1) << (FractionBits - 1)});
    const detail::UInt128 shifted = detail::ShiftRight(product, FractionBits);
    return FixedPoint<TStorage, FractionBits>::FromRaw(detail::FromMagnitude<TStorage>(shifted.m_Low, isNegative));
}

template<std::signed_integral TStorage, int FractionBits>
#if defined(_MSC_VER) && !defined(__clang__)
// MSVC 18 の /O2 ではインライン展開時に非ゼロの除数で誤った商を返すことがあります。
// 定数評価は維持し、実行時だけ呼び出し境界を残します。
__declspec(noinline)
#endif
constexpr FixedPoint<TStorage, FractionBits> operator/(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept
{
    using Fixed = FixedPoint<TStorage, FractionBits>;
    if (b.m_Raw == 0)
    {
        if (a.m_Raw == 0)
        {
            return Fixed{};
        }
        return a.m_Raw > 0 ? Fixed::Max() : Fixed::Min();
    }
    const bool isNegative = (a.m_Raw < 0) != (b.m_Raw < 0);
    const std::uint64_t divisor = detail::Magnitude(b.m_Raw);
    const detail::UInt128 dividend = detail::ShiftLeft(detail::UInt128{0, detail::Magnitude(a.m_Raw)}, FractionBits);
    const detail::UInt128Division division = detail::DivideUInt128(dividend, divisor);
    std::uint64_t quotient = division.m_Quotient.m_Low;
    // 余り r が除数 d の半分以上（r >= d - r）なら切り上げます。2r は 64 ビットをあふれ得るため、この形で比較します。
    if (division.m_Remainder >= divisor - division.m_Remainder)
    {
        ++quotient;
    }
    return Fixed::FromRaw(detail::FromMagnitude<TStorage>(quotient, isNegative));
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> Abs(FixedPoint<TStorage, FractionBits> a) noexcept
{
    return a.m_Raw < 0 ? -a : a;
}

template<std::signed_integral TStorage, int FractionBits>
constexpr FixedPoint<TStorage, FractionBits> Sqrt(FixedPoint<TStorage, FractionBits> a) noexcept
{
    if (a.m_Raw <= 0)
    {
        return FixedPoint<TStorage, FractionBits>{};
    }
    // √(raw·2^-F)·2^F = √(raw·2^F) なので、raw を F ビット左シフトした整数の平方根が結果の raw です。
    const detail::UInt128 scaled = detail::ShiftLeft(detail::UInt128{0, static_cast<std::uint64_t>(a.m_Raw)}, FractionBits);
    return FixedPoint<TStorage, FractionBits>::FromRaw(static_cast<TStorage>(detail::SqrtUInt128(scaled)));
}
}
