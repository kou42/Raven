#pragma once
#include <cmath>
#include <limits>
#include <type_traits>
namespace Raven::math
{
template<std::floating_point T>
constexpr ErrorFreeResult<T> TwoSum(T a, T b) noexcept
{
    const T s = a + b;
    const T bVirtual = s - a;
    const T aVirtual = s - bVirtual;
    const T bRoundoff = b - bVirtual;
    const T aRoundoff = a - aVirtual;
    return ErrorFreeResult<T>{s, aRoundoff + bRoundoff};
}

template<std::floating_point T>
constexpr ErrorFreeResult<T> FastTwoSum(T a, T b) noexcept
{
    const T s = a + b;
    const T bVirtual = s - a;
    return ErrorFreeResult<T>{s, b - bVirtual};
}

template<std::floating_point T>
ErrorFreeResult<T> TwoProduct(T a, T b) noexcept
{
    const T p = a * b;
    return ErrorFreeResult<T>{p, std::fma(a, b, -p)};
}

template<std::floating_point T>
constexpr DoubleWord<T> DoubleWord<T>::FromValue(T value) noexcept
{
    return DoubleWord{value, T(0)};
}

template<std::floating_point T>
constexpr DoubleWord<T> DoubleWord<T>::FromSum(T high, T low) noexcept
{
    const ErrorFreeResult<T> sum = TwoSum(high, low);
    return DoubleWord{sum.m_Value, sum.m_Error};
}

template<std::floating_point T>
constexpr T DoubleWord<T>::ToValue() const noexcept
{
    return m_High + m_Low;
}

template<std::floating_point T>
constexpr DoubleWord<T> operator-(const DoubleWord<T>& a) noexcept
{
    return DoubleWord<T>{-a.m_High, -a.m_Low};
}

template<std::floating_point T>
constexpr DoubleWord<T> operator+(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept
{
    // Algorithm 6（AccurateDWPlusDW）。上位どうし・下位どうしを TwoSum で足してから2回正規化します。
    const ErrorFreeResult<T> high = TwoSum(a.m_High, b.m_High);
    const ErrorFreeResult<T> low = TwoSum(a.m_Low, b.m_Low);
    const T c = high.m_Error + low.m_Value;
    const ErrorFreeResult<T> v = FastTwoSum(high.m_Value, c);
    const T w = low.m_Error + v.m_Error;
    const ErrorFreeResult<T> z = FastTwoSum(v.m_Value, w);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
constexpr DoubleWord<T> operator+(const DoubleWord<T>& a, T b) noexcept
{
    // Algorithm 4（DWPlusFP）です。
    const ErrorFreeResult<T> s = TwoSum(a.m_High, b);
    const T v = a.m_Low + s.m_Error;
    const ErrorFreeResult<T> z = FastTwoSum(s.m_Value, v);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
constexpr DoubleWord<T> operator-(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept
{
    return a + (-b);
}

template<std::floating_point T>
constexpr DoubleWord<T> operator-(const DoubleWord<T>& a, T b) noexcept
{
    return a + (-b);
}

template<std::floating_point T>
DoubleWord<T> operator*(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept
{
    // Algorithm 12（DWTimesDW3、FMA 使用）です。下位どうしの積 a.low·b.low も含めて誤差項を集めます。
    const ErrorFreeResult<T> c = TwoProduct(a.m_High, b.m_High);
    const T tl0 = a.m_Low * b.m_Low;
    const T tl1 = std::fma(a.m_High, b.m_Low, tl0);
    const T cl2 = std::fma(a.m_Low, b.m_High, tl1);
    const T cl3 = c.m_Error + cl2;
    const ErrorFreeResult<T> z = FastTwoSum(c.m_Value, cl3);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
DoubleWord<T> operator*(const DoubleWord<T>& a, T b) noexcept
{
    // Algorithm 9（DWTimesFP3、FMA 使用）です。
    const ErrorFreeResult<T> c = TwoProduct(a.m_High, b);
    const T cl3 = std::fma(a.m_Low, b, c.m_Error);
    const ErrorFreeResult<T> z = FastTwoSum(c.m_Value, cl3);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
DoubleWord<T> operator/(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept
{
    // Algorithm 17（DWDivDW2）。上位の商 th を求め、残差 a - b·th を b.high で割って補正します。
    const T th = a.m_High / b.m_High;
    const DoubleWord<T> r = b * th;
    const T piHigh = a.m_High - r.m_High;
    const T deltaLow = a.m_Low - r.m_Low;
    const T delta = piHigh + deltaLow;
    const T tl = delta / b.m_High;
    const ErrorFreeResult<T> z = FastTwoSum(th, tl);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
DoubleWord<T> operator/(const DoubleWord<T>& a, T b) noexcept
{
    // Algorithm 15（DWDivFP3）。
    const T th = a.m_High / b;
    const ErrorFreeResult<T> p = TwoProduct(th, b);
    const T deltaHigh = a.m_High - p.m_Value;
    const T deltaTemp = deltaHigh - p.m_Error;
    const T delta = deltaTemp + a.m_Low;
    const T tl = delta / b;
    const ErrorFreeResult<T> z = FastTwoSum(th, tl);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
constexpr bool operator<(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept
{
    return a.m_High < b.m_High || (a.m_High == b.m_High && a.m_Low < b.m_Low);
}

template<std::floating_point T>
constexpr DoubleWord<T> Abs(const DoubleWord<T>& a) noexcept
{
    return (a.m_High < 0 || (a.m_High == 0 && a.m_Low < 0)) ? -a : a;
}

template<std::floating_point T>
DoubleWord<T> Sqrt(const DoubleWord<T>& a) noexcept
{
    if (a.m_High <= 0)
    {
        return a.m_High == 0 ? DoubleWord<T>{} : DoubleWord<T>{std::numeric_limits<T>::quiet_NaN(), T(0)};
    }
    // s = √a.high を初期値に、Newton 法 s' = s + (a - s²)/(2s) を1回適用します（2次収束で精度がほぼ2倍になります）。
    const T s = std::sqrt(a.m_High);
    const ErrorFreeResult<T> square = TwoProduct(s, s);
    const T residual = ((a.m_High - square.m_Value) - square.m_Error) + a.m_Low;
    const T correction = residual / (T(2) * s);
    const ErrorFreeResult<T> z = FastTwoSum(s, correction);
    return DoubleWord<T>{z.m_Value, z.m_Error};
}

template<std::floating_point T>
constexpr DoubleWord<T> DoubleWordPi() noexcept
{
    if constexpr (std::is_same_v<T, float>)
    {
        return DoubleWord<T>{3.1415927410125732f, -8.742277657347586e-08f};
    }
    else
    {
        return DoubleWord<T>{3.141592653589793, 1.2246467991473532e-16};
    }
}

template<std::floating_point T>
constexpr DoubleWord<T> DoubleWordHalfPi() noexcept
{
    if constexpr (std::is_same_v<T, float>)
    {
        return DoubleWord<T>{1.5707963705062866f, -4.371138828673793e-08f};
    }
    else
    {
        return DoubleWord<T>{1.5707963267948966, 6.123233995736766e-17};
    }
}

template<std::floating_point T>
constexpr DoubleWord<T> DoubleWordLn2() noexcept
{
    if constexpr (std::is_same_v<T, float>)
    {
        return DoubleWord<T>{0.6931471824645996f, -1.9046542121259336e-09f};
    }
    else
    {
        return DoubleWord<T>{0.6931471805599453, 2.3190468138462996e-17};
    }
}

namespace detail
{
// 2^k を掛けます（誤差なし。結果が正規化数の範囲であることが前提）。
template<std::floating_point T>
DoubleWord<T> ScaleByPowerOfTwo(const DoubleWord<T>& a, int k) noexcept
{
    return DoubleWord<T>{std::ldexp(a.m_High, k), std::ldexp(a.m_Low, k)};
}

// double-word の精度の 2^-(2p) 程度まで級数を打ち切るための判定値です。
template<std::floating_point T>
constexpr T DoubleWordSeriesEpsilon() noexcept
{
    return std::numeric_limits<T>::epsilon() * std::numeric_limits<T>::epsilon() * T(0.01);
}

// |x| <= π/4 での sin / cos の Taylor 級数です。
template<std::floating_point T>
DoubleWord<T> SinTaylor(const DoubleWord<T>& x) noexcept
{
    const DoubleWord<T> square = x * x;
    DoubleWord<T> term = x;
    DoubleWord<T> sum = x;
    for (int n = 1; n < 40; ++n)
    {
        term = -(term * square) / static_cast<T>((2 * n) * (2 * n + 1));
        sum = sum + term;
        if (std::abs(term.m_High) <= DoubleWordSeriesEpsilon<T>() * std::abs(sum.m_High))
        {
            break;
        }
    }
    return sum;
}

template<std::floating_point T>
DoubleWord<T> CosTaylor(const DoubleWord<T>& x) noexcept
{
    const DoubleWord<T> square = x * x;
    DoubleWord<T> term = DoubleWord<T>::FromValue(T(1));
    DoubleWord<T> sum = term;
    for (int n = 1; n < 40; ++n)
    {
        term = -(term * square) / static_cast<T>((2 * n - 1) * (2 * n));
        sum = sum + term;
        if (std::abs(term.m_High) <= DoubleWordSeriesEpsilon<T>())
        {
            break;
        }
    }
    return sum;
}

// x = k·π/2 + r に還元し、k mod 4 と r を返します。
template<std::floating_point T>
DoubleWord<T> ReduceByHalfPi(const DoubleWord<T>& x, int& quadrant) noexcept
{
    const DoubleWord<T> halfPi = DoubleWordHalfPi<T>();
    const T k = std::nearbyint((x / halfPi).m_High);
    quadrant = static_cast<int>(static_cast<long long>(k) & 3);
    return x - halfPi * k;
}
}

template<std::floating_point T>
DoubleWord<T> Exp(const DoubleWord<T>& x) noexcept
{
    if (std::isnan(x.m_High) == true)
    {
        return x;
    }
    // オーバーフロー・アンダーフローの境界は T の exp と同じ判定にします。
    if (x.m_High > std::log(std::numeric_limits<T>::max()))
    {
        return DoubleWord<T>{std::numeric_limits<T>::infinity(), T(0)};
    }
    if (x.m_High < std::log(std::numeric_limits<T>::denorm_min()))
    {
        return DoubleWord<T>{};
    }
    // x = k·ln2 + r、さらに r を 2^S で割って小さくしてから expm1 を級数で求め、
    // (1 + m)² - 1 = m·(m + 2) を S 回適用して元に戻します。exp ではなく expm1 で2乗すると、2乗の繰り返しで相対誤差が増幅されません。
    constexpr int SquaringCount = 10;
    const DoubleWord<T> ln2 = DoubleWordLn2<T>();
    const T k = std::nearbyint(x.m_High / ln2.m_High);
    const DoubleWord<T> r = detail::ScaleByPowerOfTwo(x - ln2 * k, -SquaringCount);
    DoubleWord<T> term = r;
    DoubleWord<T> expm1 = r;
    for (int n = 2; n < 40; ++n)
    {
        term = (term * r) / static_cast<T>(n);
        expm1 = expm1 + term;
        if (std::abs(term.m_High) <= detail::DoubleWordSeriesEpsilon<T>() * std::abs(expm1.m_High))
        {
            break;
        }
    }
    for (int i = 0; i < SquaringCount; ++i)
    {
        expm1 = expm1 * (expm1 + T(2));
    }
    const DoubleWord<T> result = expm1 + T(1);
    // 2^k が1回で表せない場合（結果が非正規化数に近い場合など）に備え、2回に分けて掛けます。
    const int exponent = static_cast<int>(k);
    const int half = exponent / 2;
    return detail::ScaleByPowerOfTwo(detail::ScaleByPowerOfTwo(result, half), exponent - half);
}

template<std::floating_point T>
DoubleWord<T> Log(const DoubleWord<T>& x) noexcept
{
    if ((x.m_High > 0) == false)
    {
        return DoubleWord<T>{x.m_High == 0 ? -std::numeric_limits<T>::infinity() : std::numeric_limits<T>::quiet_NaN(), T(0)};
    }
    if (std::isinf(x.m_High) == true)
    {
        return x;
    }
    // y0 = log(x.high) を初期値に Newton 法 y = y0 + x·exp(-y0) - 1 を1回適用します（exp の精度で決まる約 2 倍の精度になります）。
    const DoubleWord<T> y0 = DoubleWord<T>::FromValue(std::log(x.m_High));
    return y0 + (x * Exp(-y0) - T(1));
}

template<std::floating_point T>
DoubleWord<T> Sin(const DoubleWord<T>& x) noexcept
{
    if (std::isfinite(x.m_High) == false)
    {
        return DoubleWord<T>{std::numeric_limits<T>::quiet_NaN(), T(0)};
    }
    int quadrant = 0;
    const DoubleWord<T> r = detail::ReduceByHalfPi(x, quadrant);
    switch (quadrant)
    {
    case 0:
        return detail::SinTaylor(r);
    case 1:
        return detail::CosTaylor(r);
    case 2:
        return -detail::SinTaylor(r);
    default:
        return -detail::CosTaylor(r);
    }
}

template<std::floating_point T>
DoubleWord<T> Cos(const DoubleWord<T>& x) noexcept
{
    if (std::isfinite(x.m_High) == false)
    {
        return DoubleWord<T>{std::numeric_limits<T>::quiet_NaN(), T(0)};
    }
    int quadrant = 0;
    const DoubleWord<T> r = detail::ReduceByHalfPi(x, quadrant);
    switch (quadrant)
    {
    case 0:
        return detail::CosTaylor(r);
    case 1:
        return -detail::SinTaylor(r);
    case 2:
        return -detail::CosTaylor(r);
    default:
        return detail::SinTaylor(r);
    }
}
}
