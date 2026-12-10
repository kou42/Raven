#pragma once
#include <array>
#include <cmath>
#include <limits>
namespace Raven::math
{
namespace detail
{
inline constexpr std::array<std::uint32_t, HaltonMaxDimension> HaltonPrimes = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97, 101, 103, 107, 109, 113, 127, 131};

// [0,1) の契約を守るため、丸めで 1 になった値を 1 直下の表現可能値へ切り下げます。
template<std::floating_point T>
T ClampBelowOne(T value)
{
    constexpr T OneMinusEpsilon = T(1) - std::numeric_limits<T>::epsilon() / T(2);
    return value < OneMinusEpsilon ? value : OneMinusEpsilon;
}

// Joe-Kuo の方向数の初期値です。m_Degree は原始多項式の次数 s、m_Coefficients は中間係数 a（最上位が x^(s-1) の係数）、
// m_Initial は m_1 .. m_s です。0次元目は特別扱い（van der Corput）で、表には含めません。
struct SobolPolynomial
{
    std::uint32_t m_Degree;
    std::uint32_t m_Coefficients;
    std::array<std::uint32_t, 8> m_Initial;
};

inline constexpr std::array<SobolPolynomial, SobolMaxDimension - 1> SobolPolynomials = {{
    {1, 0, {1}},
    {2, 1, {1, 3}},
    {3, 1, {1, 3, 1}},
    {3, 2, {1, 1, 1}},
    {4, 1, {1, 1, 3, 3}},
    {4, 4, {1, 3, 5, 13}},
    {5, 2, {1, 1, 5, 5, 17}},
    {5, 4, {1, 1, 5, 5, 5}},
    {5, 7, {1, 1, 7, 11, 19}},
    {5, 11, {1, 1, 5, 1, 1}},
    {5, 13, {1, 1, 1, 3, 11}},
    {5, 14, {1, 3, 5, 5, 31}},
    {6, 1, {1, 3, 3, 9, 7, 49}},
    {6, 13, {1, 1, 1, 15, 21, 21}},
    {6, 16, {1, 3, 1, 13, 27, 49}},
}};

using SobolDirectionTable = std::array<std::array<std::uint32_t, 32>, SobolMaxDimension>;

// 方向数 V_k（k = 1..32、配列では k-1）をコンパイル時に計算します。
// V_k = m_k · 2^(32-k)。k > s は V_k = a₁V_(k-1) ⊕ ... ⊕ a_(s-1)V_(k-s+1) ⊕ V_(k-s) ⊕ (V_(k-s) >> s) の漸化式です。
consteval SobolDirectionTable BuildSobolDirections()
{
    SobolDirectionTable table{};
    for (std::uint32_t k = 0; k < 32; ++k)
    {
        table[0][k] = std::uint32_t{1} << (31 - k);
    }
    for (std::uint32_t dimension = 1; dimension < SobolMaxDimension; ++dimension)
    {
        const SobolPolynomial& polynomial = SobolPolynomials[dimension - 1];
        const std::uint32_t s = polynomial.m_Degree;
        std::array<std::uint32_t, 32>& v = table[dimension];
        for (std::uint32_t k = 0; k < s; ++k)
        {
            v[k] = polynomial.m_Initial[k] << (31 - k);
        }
        for (std::uint32_t k = s; k < 32; ++k)
        {
            std::uint32_t value = v[k - s] ^ (v[k - s] >> s);
            for (std::uint32_t j = 1; j < s; ++j)
            {
                if (((polynomial.m_Coefficients >> (s - 1 - j)) & 1) != 0)
                {
                    value ^= v[k - j];
                }
            }
            v[k] = value;
        }
    }
    return table;
}

inline constexpr SobolDirectionTable SobolDirections = BuildSobolDirections();
}

template<std::floating_point T>
T RadicalInverse(std::uint64_t index, std::uint32_t base)
{
    if (base < 2)
    {
        return 0;
    }
    // 桁を整数で反転し、最後に1回だけ割ります。桁ごとに浮動小数点で加算するより丸め誤差が小さくなります。
    // reversed が 2^64 を超えないよう、base^digits が 2^53 程度に収まる範囲（double で正確な範囲）で打ち切ります。
    const double inverseBase = 1.0 / static_cast<double>(base);
    std::uint64_t reversed = 0;
    double scale = 1.0;
    while (index > 0 && scale > 0x1.0p-53)
    {
        const std::uint64_t next = index / base;
        const std::uint64_t digit = index - next * base;
        reversed = reversed * base + digit;
        scale *= inverseBase;
        index = next;
    }
    return detail::ClampBelowOne(static_cast<T>(static_cast<double>(reversed) * scale));
}

template<std::floating_point T>
T Halton(std::uint64_t index, std::uint32_t dimension)
{
    if (dimension >= HaltonMaxDimension)
    {
        return 0;
    }
    return RadicalInverse<T>(index, detail::HaltonPrimes[dimension]);
}

template<std::floating_point T, std::size_t N>
requires (N >= 1 && N <= HaltonMaxDimension)
DenseVector<T, N> HaltonPoint(std::uint64_t index)
{
    DenseVector<T, N> point{};
    for (std::size_t i = 0; i < N; ++i)
    {
        point[i] = Halton<T>(index, static_cast<std::uint32_t>(i));
    }
    return point;
}

template<std::floating_point T, std::size_t N>
requires (N >= 1 && N <= HaltonMaxDimension + 1)
DenseVector<T, N> HammersleyPoint(std::uint64_t index, std::uint64_t count)
{
    DenseVector<T, N> point{};
    if (count == 0 || index >= count)
    {
        return point;
    }
    point[0] = detail::ClampBelowOne(static_cast<T>(static_cast<double>(index) / static_cast<double>(count)));
    for (std::size_t i = 1; i < N; ++i)
    {
        point[i] = Halton<T>(index, static_cast<std::uint32_t>(i - 1));
    }
    return point;
}

template<std::floating_point T>
T Sobol(std::uint32_t index, std::uint32_t dimension)
{
    if (dimension >= SobolMaxDimension)
    {
        return 0;
    }
    // Gray code g = i ⊕ (i >> 1) の立っているビット k について V_(k+1) を xor します。
    // 連続する index の Gray code は1bitだけ異なるため、逐次生成（Antonov-Saleev）と同じ点列になります。
    const std::uint32_t gray = index ^ (index >> 1);
    std::uint32_t value = 0;
    for (std::uint32_t k = 0; k < 32; ++k)
    {
        if (((gray >> k) & 1) != 0)
        {
            value ^= detail::SobolDirections[dimension][k];
        }
    }
    return detail::ClampBelowOne(static_cast<T>(static_cast<double>(value) * 0x1.0p-32));
}

template<std::floating_point T, std::size_t N>
requires (N >= 1 && N <= SobolMaxDimension)
DenseVector<T, N> SobolPoint(std::uint32_t index)
{
    DenseVector<T, N> point{};
    for (std::size_t i = 0; i < N; ++i)
    {
        point[i] = Sobol<T>(index, static_cast<std::uint32_t>(i));
    }
    return point;
}
}
