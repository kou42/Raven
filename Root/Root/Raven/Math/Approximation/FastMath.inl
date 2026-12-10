#pragma once
#include "Raven/Math/MathConstants.h"
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
namespace Raven::math::fast
{
namespace detail
{
// 以下の係数は Raven::math::RemezPolynomial（MinimaxErrorKind::Relative）で求めた最良近似多項式の昇冪係数です。
// 括弧内は double で評価したときの近似そのものの最大相対誤差（丸め誤差を含まない）です。
// sin(x)/x ≈ P(x²)、x² ∈ [0, (π/4)²]、3次（3.2e-9）。
inline constexpr double FastSinCoefficients[] = {0.99999999676179807, -0.16666650224239807, 0.0083320164530745339, -0.00019501822014871321};
// cos(x) ≈ P(x²)、x² ∈ [0, (π/4)²]、4次（5.6e-11）。
inline constexpr double FastCosCoefficients[] = {0.99999999994393762, -0.49999999571557191, 0.041666613233493403, -0.0013886529147659186, 2.4372679219977686e-05};
// exp(r) ≈ P(r)、r ∈ [-ln2/2, ln2/2]、6次（1.9e-9）。
inline constexpr double FastExpCoefficients[] = {1.0000000005541667, 1.0000000363231991, 0.49999992079816657, 0.16666420169847371, 0.041668225569486579, 0.0083748158044276624, 0.0013836845993275451};
// log(1 + f)/f ≈ P(f)、f ∈ [√2/2 - 1, √2 - 1]、9次（4.1e-9）。
inline constexpr double FastLogCoefficients[] = {0.99999999995909239, -0.49999988289729824, 0.33333325992406904, -0.25001586556235672, 0.20001968556539818, -0.16609012786361951, 0.14181834211890448, -0.13243460869666826, 0.12904665276504659, -0.076211226088026288};
// atan(t)/t ≈ P(t²)、t ∈ [0, 1]、8次（1.5e-8）。
inline constexpr double FastAtanCoefficients[] = {0.99999998476596585, -0.33333073345914283, 0.19992619400743528, -0.14203644520954706, 0.10640934227851363, -0.0750429497715175, 0.042691524518504095, -0.016068632166764463, 0.0028498903987836458};

// 型ごとの定数です。
template<class T>
struct FastMathTraits;

template<>
struct FastMathTraits<float>
{
    using Bits = std::uint32_t;
    static constexpr int MantissaBits = 23;
    static constexpr int ExponentBias = 127;
    // x + RoundingBias - RoundingBias で |x| < 2^22 の値を最近接偶数の整数に丸めます。
    static constexpr float RoundingBias = 12582912.0f;
    // π/2 を3つの float の和で表した Cody–Waite 定数です（Cephes の sinf が使う π/4 の分割 DP1..DP3 の2倍）。
    // 上位部分の仮数は8ビットしかないため、k·PiOver2High は |k| < 2^15 で誤差なく計算できます。
    static constexpr float PiOver2High = 1.5703125f;
    static constexpr float PiOver2Middle = 4.837512969970703125e-4f;
    static constexpr float PiOver2Low = 7.54978995489188216e-8f;
    // ln2 の Cody–Waite 分割です（Cephes の expf の C1, C2）。上位部分は仮数9ビットです。
    static constexpr float Ln2High = 0.693359375f;
    static constexpr float Ln2Low = -2.12194440e-4f;
    // exp(x) が有限になる最大の x（ln(FLT_MAX) より少し小さい値）と、0 にならない最小の x（ln(最小の非正規化数) 付近）です。
    static constexpr float ExpMaxInput = 88.7228317f;
    static constexpr float ExpMinInput = -103.972076f;
    // 非正規化数を正規化するための倍率 2^24 です。
    static constexpr float SubnormalScale = 16777216.0f;
    static constexpr int SubnormalScaleExponent = 24;
    // 1 回の Newton 反復後の最大相対誤差が最小になるよう、[1, 4) の格子で数値探索した初期値の定数です。
    static constexpr Bits InvSqrtMagic = 0x5f375a7fu;
    static constexpr Bits ReciprocalMagic = 0x7ef311bcu;
};

template<>
struct FastMathTraits<double>
{
    using Bits = std::uint64_t;
    static constexpr int MantissaBits = 52;
    static constexpr int ExponentBias = 1023;
    static constexpr double RoundingBias = 6755399441055744.0;
    // π/2 を3つの double の和で表した Cody–Waite 定数です（fdlibm の pio2_1, pio2_2, pio2_2t）。上位部分の仮数は33ビットです。
    static constexpr double PiOver2High = 1.57079632673412561417e+00;
    static constexpr double PiOver2Middle = 6.07710050630396597660e-11;
    static constexpr double PiOver2Low = 2.02226624879595063154e-21;
    // ln2 の Cody–Waite 分割です（fdlibm の ln2_hi, ln2_lo）。上位部分は下位 32 ビットが 0 です。
    static constexpr double Ln2High = 6.93147180369123816490e-01;
    static constexpr double Ln2Low = 1.90821492927058770002e-10;
    static constexpr double ExpMaxInput = 709.782712893383973096;
    static constexpr double ExpMinInput = -745.133219101941108420;
    static constexpr double SubnormalScale = 18014398509481984.0;
    static constexpr int SubnormalScaleExponent = 54;
    static constexpr Bits InvSqrtMagic = 0x5fe6eb4f609bd201ull;
    static constexpr Bits ReciprocalMagic = 0x7fde623850277855ull;
};

template<class T, std::size_t N>
constexpr T FastPolynomial(const double (&coefficients)[N], T x) noexcept
{
    T result = static_cast<T>(coefficients[N - 1]);
    for (std::size_t i = N - 1; i > 0; --i)
    {
        result = result * x + static_cast<T>(coefficients[i - 1]);
    }
    return result;
}

// |x| < 2^(仮数ビット数 - 1) の値を最近接偶数の整数値へ丸めます（std::nearbyint より速い）。
template<class T>
T RoundToNearestInteger(T x) noexcept
{
    // volatile 等は使わず、通常の浮動小数点演算の順序に依存します（-ffast-math では最適化で消える可能性があります）。
    const T biased = x + FastMathTraits<T>::RoundingBias;
    return biased - FastMathTraits<T>::RoundingBias;
}

// 2^k を指数部を直接組み立てて作ります。k は正規化数の範囲（[1 - bias, bias]）であることが前提です。
template<class T>
T PowerOfTwo(int k) noexcept
{
    using Traits = FastMathTraits<T>;
    using Bits = typename Traits::Bits;
    return std::bit_cast<T>(static_cast<Bits>(static_cast<Bits>(k + Traits::ExponentBias) << Traits::MantissaBits));
}
}

template<UlpFloat T>
FastSinCosResult<T> FastSinCos(T x) noexcept
{
    using Traits = detail::FastMathTraits<T>;
    if ((std::abs(x) <= FastTrigonometryMaxInput<T>) == false)
    {
        return FastSinCosResult<T>{std::sin(x), std::cos(x)};
    }
    // x = k·π/2 + r、|r| <= π/4 に還元します。π/2 を3分割して順に引くことで、k·π/2 の丸め誤差を r に持ち込みません（Cody–Waite）。
    const T k = detail::RoundToNearestInteger(x * (T(2) * InvPiV<T>));
    const T r = ((x - k * Traits::PiOver2High) - k * Traits::PiOver2Middle) - k * Traits::PiOver2Low;
    const T u = r * r;
    const T s = r * detail::FastPolynomial(detail::FastSinCoefficients, u);
    const T c = detail::FastPolynomial(detail::FastCosCoefficients, u);
    // k を 4 で割った余りで象限を決めます: sin(r + kπ/2) = (sin r, cos r, -sin r, -cos r)。
    const int quadrant = static_cast<int>(static_cast<long long>(k) & 3);
    switch (quadrant)
    {
    case 0:
        return FastSinCosResult<T>{s, c};
    case 1:
        return FastSinCosResult<T>{c, -s};
    case 2:
        return FastSinCosResult<T>{-s, -c};
    default:
        return FastSinCosResult<T>{-c, s};
    }
}

template<UlpFloat T>
T FastSin(T x) noexcept
{
    return FastSinCos(x).m_Sin;
}

template<UlpFloat T>
T FastCos(T x) noexcept
{
    return FastSinCos(x).m_Cos;
}

template<UlpFloat T>
T FastTan(T x) noexcept
{
    const FastSinCosResult<T> result = FastSinCos(x);
    return result.m_Sin / result.m_Cos;
}

template<UlpFloat T>
T FastAtan2(T y, T x) noexcept
{
    const T absX = std::abs(x);
    const T absY = std::abs(y);
    if (std::isfinite(absX) == false || std::isfinite(absY) == false || (absX == 0 && absY == 0))
    {
        return std::atan2(y, x);
    }
    // 小さい方を大きい方で割って t ∈ [0, 1] にし、atan(t) を多項式で近似してから象限を復元します。
    const bool isSteep = absY > absX;
    const T t = isSteep == true ? absX / absY : absY / absX;
    T angle = t * detail::FastPolynomial(detail::FastAtanCoefficients, t * t);
    if (isSteep == true)
    {
        angle = HalfPiV<T> - angle;
    }
    if (std::signbit(x) == true)
    {
        angle = PiV<T> - angle;
    }
    return std::signbit(y) == true ? -angle : angle;
}

template<UlpFloat T>
T FastExp(T x) noexcept
{
    using Traits = detail::FastMathTraits<T>;
    if (std::isnan(x) == true)
    {
        return x;
    }
    if (x > Traits::ExpMaxInput)
    {
        return std::numeric_limits<T>::infinity();
    }
    if (x < Traits::ExpMinInput)
    {
        return 0;
    }
    // x = k·ln2 + r、|r| <= ln2/2 に還元し、exp(x) = 2^k·exp(r) とします。
    const T k = detail::RoundToNearestInteger(x * std::numbers::log2e_v<T>);
    const T r = (x - k * Traits::Ln2High) - k * Traits::Ln2Low;
    const T p = detail::FastPolynomial(detail::FastExpCoefficients, r);
    // k は [-1075, 1024] 程度まで取り得るため、2^k を2つの正規化数 2^k1·2^k2 に分けて掛けます（1つでは表せない場合があるため）。
    const int exponent = static_cast<int>(k);
    const int half = exponent / 2;
    return p * detail::PowerOfTwo<T>(half) * detail::PowerOfTwo<T>(exponent - half);
}

template<UlpFloat T>
T FastLog(T x) noexcept
{
    using Traits = detail::FastMathTraits<T>;
    using Bits = typename Traits::Bits;
    if ((x > 0) == false)
    {
        return x == 0 ? -std::numeric_limits<T>::infinity() : std::numeric_limits<T>::quiet_NaN();
    }
    if (std::isinf(x) == true)
    {
        return x;
    }
    int exponentAdjust = 0;
    if (x < std::numeric_limits<T>::min())
    {
        // 非正規化数は指数部から指数を読めないため、2^S を掛けて正規化してから S を引き戻します。
        x *= Traits::SubnormalScale;
        exponentAdjust = Traits::SubnormalScaleExponent;
    }
    // x = m·2^e、m ∈ [√2/2, √2) に分解します。m を 1 の近くに取ることで f = m - 1 が小さくなり、多項式の誤差が小さくなります。
    const Bits bits = std::bit_cast<Bits>(x);
    constexpr Bits MantissaMask = (Bits(1) << Traits::MantissaBits) - 1;
    int exponent = static_cast<int>(bits >> Traits::MantissaBits) - Traits::ExponentBias - exponentAdjust;
    T m = std::bit_cast<T>(static_cast<Bits>((bits & MantissaMask) | (static_cast<Bits>(Traits::ExponentBias) << Traits::MantissaBits)));
    if (m > Sqrt2V<T>)
    {
        m *= T(0.5);
        ++exponent;
    }
    // m ∈ [0.70, 1.42) なので m - 1 は Sterbenz の補題により誤差なく計算できます。
    const T f = m - T(1);
    const T e = static_cast<T>(exponent);
    return e * Traits::Ln2High + (f * detail::FastPolynomial(detail::FastLogCoefficients, f) + e * Traits::Ln2Low);
}

template<UlpFloat T>
T FastInvSqrt(T x, int newtonIterations) noexcept
{
    using Traits = detail::FastMathTraits<T>;
    using Bits = typename Traits::Bits;
    // 指数部を半分にして符号を反転する操作をビット列の右シフトと減算で近似し、1/√x の初期値を得ます。
    T y = std::bit_cast<T>(static_cast<Bits>(Traits::InvSqrtMagic - (std::bit_cast<Bits>(x) >> 1)));
    const T halfX = T(0.5) * x;
    for (int i = 0; i < newtonIterations; ++i)
    {
        y = y * (T(1.5) - halfX * y * y);
    }
    return y;
}

template<UlpFloat T>
T FastReciprocal(T x, int newtonIterations) noexcept
{
    using Traits = detail::FastMathTraits<T>;
    using Bits = typename Traits::Bits;
    // 符号ビットを外して |x| の逆数の初期値を作り、最後に符号を戻します（ビット列の減算は正の値でしか成り立たないため）。
    constexpr Bits SignMask = Bits(1) << (sizeof(Bits) * 8 - 1);
    const Bits bits = std::bit_cast<Bits>(x);
    const T absX = std::bit_cast<T>(static_cast<Bits>(bits & ~SignMask));
    T y = std::bit_cast<T>(static_cast<Bits>(Traits::ReciprocalMagic - (bits & ~SignMask)));
    for (int i = 0; i < newtonIterations; ++i)
    {
        y = y * (T(2) - absX * y);
    }
    return std::bit_cast<T>(static_cast<Bits>(std::bit_cast<Bits>(y) | (bits & SignMask)));
}
}
