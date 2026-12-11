#pragma once
#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <bit>
#include <cmath>
namespace Raven::math
{
// ===== 色空間 =====
template<std::floating_point T>
T LinearToSRGB(T linear)
{
    if (linear <= T(0.0031308))
    {
        return T(12.92) * linear;
    }
    return T(1.055) * std::pow(linear, T(1) / T(2.4)) - T(0.055);
}

template<std::floating_point T>
T SRGBToLinear(T encoded)
{
    if (encoded <= T(0.04045))
    {
        return encoded / T(12.92);
    }
    return std::pow((encoded + T(0.055)) / T(1.055), T(2.4));
}

template<std::floating_point T>
T ApplyExposure(T color, T exposureEV)
{
    return color * std::exp2(exposureEV);
}

// ===== トーンマッピング =====
template<std::floating_point T>
T ToneMapReinhard(T x)
{
    x = std::max(x, T(0));
    return x / (T(1) + x);
}

template<std::floating_point T>
T ToneMapReinhardExtended(T x, T whitePoint)
{
    if ((whitePoint > 0) == false)
    {
        return ToneMapReinhard(x);
    }
    x = std::max(x, T(0));
    const T mapped = x * (T(1) + x / (whitePoint * whitePoint)) / (T(1) + x);
    return std::min(mapped, T(1));
}

template<std::floating_point T>
T ToneMapAcesApproximation(T x)
{
    x = std::max(x, T(0));
    const T numerator = x * (T(2.51) * x + T(0.03));
    const T denominator = x * (T(2.43) * x + T(0.59)) + T(0.14);
    return std::clamp(numerator / denominator, T(0), T(1));
}

// ===== BRDF の構成要素 =====
template<std::floating_point T>
T FresnelDielectric(T cosThetaI, T eta)
{
    if (std::isfinite(eta) == false || eta <= 0)
    {
        return NaNV<T>;
    }
    cosThetaI = std::clamp(cosThetaI, T(0), T(1));
    // Snell の法則 sinθt = sinθi / eta。
    const T sinThetaTSquared = (T(1) - cosThetaI * cosThetaI) / (eta * eta);
    if (sinThetaTSquared >= 1)
    {
        return 1;
    }
    const T cosThetaT = std::sqrt(T(1) - sinThetaTSquared);
    // r_s = (n_i cosθi - n_t cosθt)/(n_i cosθi + n_t cosθt)、r_p = (n_t cosθi - n_i cosθt)/(n_t cosθi + n_i cosθt) を n_i で割った形です。
    const T rs = (cosThetaI - eta * cosThetaT) / (cosThetaI + eta * cosThetaT);
    const T rp = (eta * cosThetaI - cosThetaT) / (eta * cosThetaI + cosThetaT);
    return (rs * rs + rp * rp) / T(2);
}

template<std::floating_point T>
T FresnelSchlick(T cosTheta, T f0)
{
    const T m = T(1) - std::clamp(cosTheta, T(0), T(1));
    const T m2 = m * m;
    return f0 + (T(1) - f0) * (m2 * m2 * m);
}

template<std::floating_point T>
T FresnelF0FromIor(T eta)
{
    const T r = (eta - T(1)) / (eta + T(1));
    return r * r;
}

template<std::floating_point T>
T DistributionGGX(T cosThetaH, T alpha)
{
    if (cosThetaH <= 0 || alpha <= 0)
    {
        return 0;
    }
    const T alpha2 = alpha * alpha;
    const T cos2 = cosThetaH * cosThetaH;
    const T denominator = cos2 * (alpha2 - T(1)) + T(1);
    return alpha2 / (PiV<T> * denominator * denominator);
}

template<std::floating_point T>
T DistributionBeckmann(T cosThetaH, T alpha)
{
    if (cosThetaH <= 0 || alpha <= 0)
    {
        return 0;
    }
    const T cos2 = cosThetaH * cosThetaH;
    // tan²θ = (1 - cos²θ)/cos²θ
    const T tan2 = (T(1) - cos2) / cos2;
    const T alpha2 = alpha * alpha;
    return std::exp(-tan2 / alpha2) / (PiV<T> * alpha2 * cos2 * cos2);
}

// ===== 深度 =====
template<std::floating_point T>
T LinearizeDepth(T depth, T nearPlane, T farPlane, DepthConvention convention)
{
    if ((nearPlane > 0) == false || (farPlane > nearPlane) == false || std::isfinite(farPlane) == false)
    {
        return NaNV<T>;
    }
    const T range = farPlane - nearPlane;
    switch (convention)
    {
    case DepthConvention::ZeroToOne:
        return nearPlane * farPlane / (farPlane - depth * range);
    case DepthConvention::ReversedZeroToOne:
        return nearPlane * farPlane / (nearPlane + depth * range);
    case DepthConvention::NegativeOneToOne:
        return T(2) * nearPlane * farPlane / ((farPlane + nearPlane) - depth * range);
    }
    return NaNV<T>;
}

template<std::floating_point T>
T ViewDepthToDeviceDepth(T viewDepth, T nearPlane, T farPlane, DepthConvention convention)
{
    if ((nearPlane > 0) == false || (farPlane > nearPlane) == false || std::isfinite(farPlane) == false)
    {
        return NaNV<T>;
    }
    const T range = farPlane - nearPlane;
    switch (convention)
    {
    case DepthConvention::ZeroToOne:
        return farPlane * (viewDepth - nearPlane) / (viewDepth * range);
    case DepthConvention::ReversedZeroToOne:
        return nearPlane * (farPlane - viewDepth) / (viewDepth * range);
    case DepthConvention::NegativeOneToOne:
        return (farPlane + nearPlane) / range - T(2) * farPlane * nearPlane / (viewDepth * range);
    }
    return NaNV<T>;
}

// ===== 量子化・半精度 =====
template<unsigned Bits, std::floating_point T>
requires (Bits >= 1 && Bits <= 24)
std::uint32_t PackUNorm(T value)
{
    if (std::isnan(value) == true)
    {
        return 0;
    }
    constexpr T MaxValue = static_cast<T>((std::uint32_t{1} << Bits) - 1);
    return static_cast<std::uint32_t>(std::round(std::clamp(value, T(0), T(1)) * MaxValue));
}

template<unsigned Bits, std::floating_point T>
requires (Bits >= 1 && Bits <= 24)
T UnpackUNorm(std::uint32_t packed)
{
    constexpr std::uint32_t MaxValue = (std::uint32_t{1} << Bits) - 1;
    return static_cast<T>(std::min(packed, MaxValue)) / static_cast<T>(MaxValue);
}

template<unsigned Bits, std::floating_point T>
requires (Bits >= 2 && Bits <= 24)
std::int32_t PackSNorm(T value)
{
    if (std::isnan(value) == true)
    {
        return 0;
    }
    constexpr T MaxValue = static_cast<T>((std::int32_t{1} << (Bits - 1)) - 1);
    return static_cast<std::int32_t>(std::round(std::clamp(value, T(-1), T(1)) * MaxValue));
}

template<unsigned Bits, std::floating_point T>
requires (Bits >= 2 && Bits <= 24)
T UnpackSNorm(std::int32_t packed)
{
    constexpr std::int32_t MaxValue = (std::int32_t{1} << (Bits - 1)) - 1;
    return std::clamp(static_cast<T>(packed) / static_cast<T>(MaxValue), T(-1), T(1));
}

inline std::uint16_t FloatToHalf(float value) noexcept
{
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000U;
    const std::uint32_t exponent = (bits >> 23) & 0xffU;
    std::uint32_t mantissa = bits & 0x7fffffU;
    if (exponent == 0xffU)
    {
        if (mantissa != 0)
        {
            // NaN: quiet ビット（仮数の最上位）を立て、上位10bitの payload を保持します。
            return static_cast<std::uint16_t>(sign | 0x7c00U | 0x0200U | (mantissa >> 13));
        }
        return static_cast<std::uint16_t>(sign | 0x7c00U);
    }
    // 半精度の指数バイアス 15 へ付け替えた指数です。
    const std::int32_t halfExponent = static_cast<std::int32_t>(exponent) - 127 + 15;
    if (halfExponent >= 31)
    {
        return static_cast<std::uint16_t>(sign | 0x7c00U);
    }
    if (halfExponent <= 0)
    {
        // 非正規化数（または 0）。暗黙の先頭ビットを付けた24bit仮数を右シフトし、最近接偶数丸めをします。
        const std::int32_t shift = 14 - halfExponent;
        if (shift > 24)
        {
            // 半精度の最小非正規化数 2^-24 の半分未満のため ±0 になります。
            return static_cast<std::uint16_t>(sign);
        }
        if (exponent != 0)
        {
            mantissa |= 0x800000U;
        }
        std::uint32_t halfMantissa = mantissa >> shift;
        const std::uint32_t remainder = mantissa & ((std::uint32_t{1} << shift) - 1);
        const std::uint32_t halfway = std::uint32_t{1} << (shift - 1);
        if (remainder > halfway || (remainder == halfway && (halfMantissa & 1) != 0))
        {
            // 繰り上がりで最小正規数 0x0400 になる場合も、ビット列の加算でそのまま正しく表現されます。
            ++halfMantissa;
        }
        return static_cast<std::uint16_t>(sign | halfMantissa);
    }
    std::uint32_t half = sign | (static_cast<std::uint32_t>(halfExponent) << 10) | (mantissa >> 13);
    const std::uint32_t remainder = mantissa & 0x1fffU;
    if (remainder > 0x1000U || (remainder == 0x1000U && (half & 1) != 0))
    {
        // 仮数の繰り上がりは指数へ伝播し、最大値 65504 を超えると ∞（0x7c00）になります。
        ++half;
    }
    return static_cast<std::uint16_t>(half);
}

inline float HalfToFloat(std::uint16_t half) noexcept
{
    const std::uint32_t sign = (static_cast<std::uint32_t>(half) & 0x8000U) << 16;
    const std::uint32_t exponent = (half >> 10) & 0x1fU;
    const std::uint32_t mantissa = half & 0x3ffU;
    if (exponent == 0)
    {
        // 非正規化数（または 0）: 値は mantissa·2^-24 で、float では正規数として厳密に表現できます。
        const float magnitude = std::ldexp(static_cast<float>(mantissa), -24);
        return sign != 0 ? -magnitude : magnitude;
    }
    if (exponent == 0x1fU)
    {
        return std::bit_cast<float>(sign | 0x7f800000U | (mantissa << 13));
    }
    return std::bit_cast<float>(sign | ((exponent + 127 - 15) << 23) | (mantissa << 13));
}

// ===== 球面座標・球面調和関数 =====
template<std::floating_point T>
SphericalCoordinates<T> CartesianToSpherical(const DenseVector<T, 3>& point)
{
    SphericalCoordinates<T> result;
    result.m_Radius = std::hypot(point[0], point[1], point[2]);
    if (result.m_Radius == 0)
    {
        return result;
    }
    result.m_Polar = std::acos(std::clamp(point[2] / result.m_Radius, T(-1), T(1)));
    result.m_Azimuth = std::atan2(point[1], point[0]);
    return result;
}

template<std::floating_point T>
DenseVector<T, 3> SphericalToCartesian(const SphericalCoordinates<T>& coordinates)
{
    const T sinPolar = std::sin(coordinates.m_Polar);
    return DenseVector<T, 3>{coordinates.m_Radius * sinPolar * std::cos(coordinates.m_Azimuth), coordinates.m_Radius * sinPolar * std::sin(coordinates.m_Azimuth), coordinates.m_Radius * std::cos(coordinates.m_Polar)};
}

template<std::floating_point T>
T LegendrePolynomial(unsigned n, T x)
{
    if (n == 0)
    {
        return 1;
    }
    T previous = 1;
    T current = x;
    for (unsigned k = 1; k < n; ++k)
    {
        const T next = (static_cast<T>(2 * k + 1) * x * current - static_cast<T>(k) * previous) / static_cast<T>(k + 1);
        previous = current;
        current = next;
    }
    return current;
}

template<std::floating_point T>
T AssociatedLegendre(unsigned l, unsigned m, T x)
{
    if (m > l)
    {
        return 0;
    }
    // P_m^m = (2m-1)!!·(1-x²)^(m/2)。
    const T sinTheta = std::sqrt(std::max(T(0), (T(1) - x) * (T(1) + x)));
    T pmm = 1;
    for (unsigned i = 1; i <= m; ++i)
    {
        pmm *= static_cast<T>(2 * i - 1) * sinTheta;
    }
    if (l == m)
    {
        return pmm;
    }
    // P_(m+1)^m = x(2m+1)P_m^m、以降 (l-m)P_l^m = x(2l-1)P_(l-1)^m - (l+m-1)P_(l-2)^m。
    T previous = pmm;
    T current = x * static_cast<T>(2 * m + 1) * pmm;
    for (unsigned k = m + 2; k <= l; ++k)
    {
        const T next = (x * static_cast<T>(2 * k - 1) * current - static_cast<T>(k + m - 1) * previous) / static_cast<T>(k - m);
        previous = current;
        current = next;
    }
    return current;
}

template<std::floating_point T>
T SphericalHarmonic(int l, int m, const DenseVector<T, 3>& direction)
{
    const int absM = m < 0 ? -m : m;
    if (l < 0 || absM > l)
    {
        return 0;
    }
    // (l-|m|)!/(l+|m|)! = 1/((l-|m|+1)(l-|m|+2)···(l+|m|))
    T factorialRatio = 1;
    for (int k = l - absM + 1; k <= l + absM; ++k)
    {
        factorialRatio /= static_cast<T>(k);
    }
    const T normalization = std::sqrt(static_cast<T>(2 * l + 1) / (T(4) * PiV<T>) * factorialRatio);
    const T cosTheta = std::clamp(direction[2], T(-1), T(1));
    const T legendre = AssociatedLegendre(static_cast<unsigned>(l), static_cast<unsigned>(absM), cosTheta);
    if (m == 0)
    {
        return normalization * legendre;
    }
    const T phi = std::atan2(direction[1], direction[0]);
    const T angular = m > 0 ? std::cos(static_cast<T>(m) * phi) : std::sin(static_cast<T>(absM) * phi);
    return Sqrt2V<T> * normalization * angular * legendre;
}

template<std::floating_point T>
SphericalHarmonicsL2<T> EvaluateSphericalHarmonicsL2(const DenseVector<T, 3>& direction)
{
    const T x = direction[0];
    const T y = direction[1];
    const T z = direction[2];
    const T invSqrtPi = T(1) / std::sqrt(PiV<T>);
    // 各係数は K と P_l^m の積を多項式にまとめた値です: 1/(2√π), √3/(2√π), √15/(2√π), √5/(4√π), √15/(4√π)。
    const T c0 = invSqrtPi / T(2);
    const T c1 = Sqrt3V<T> * invSqrtPi / T(2);
    const T c2 = std::sqrt(T(15)) * invSqrtPi / T(2);
    const T c20 = std::sqrt(T(5)) * invSqrtPi / T(4);
    const T c22 = std::sqrt(T(15)) * invSqrtPi / T(4);
    return SphericalHarmonicsL2<T>{c0, c1 * y, c1 * z, c1 * x, c2 * x * y, c2 * y * z, c20 * (T(3) * z * z - T(1)), c2 * x * z, c22 * (x * x - y * y)};
}

template<std::floating_point T>
T ReconstructSphericalHarmonicsL2(const SphericalHarmonicsL2<T>& coefficients, const DenseVector<T, 3>& direction)
{
    const SphericalHarmonicsL2<T> basis = EvaluateSphericalHarmonicsL2(direction);
    T sum = 0;
    for (std::size_t i = 0; i < basis.size(); ++i)
    {
        sum += coefficients[i] * basis[i];
    }
    return sum;
}

template<std::floating_point T>
std::optional<SphericalHarmonicsL2<T>> ProjectSphericalHarmonicsL2(
    std::span<const SphericalHarmonicsSample<T>> samples)
{
    SphericalHarmonicsL2<T> result{};
    for (const auto& sample : samples)
    {
        const T squaredNorm = DenseDot(sample.m_Direction, sample.m_Direction);
        if ((std::abs(squaredNorm - T{1}) <= T{64} * std::numeric_limits<T>::epsilon()) == false ||
            std::isfinite(sample.m_Value) == false || std::isfinite(sample.m_SolidAngle) == false ||
            sample.m_SolidAngle < T{})
        {
            return std::nullopt;
        }
        const auto basis = EvaluateSphericalHarmonicsL2(sample.m_Direction);
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            result[i] += (basis[i] * sample.m_SolidAngle) * sample.m_Value;
        }
    }
    for (const T value : result)
    {
        if (std::isfinite(value) == false)
        {
            return std::nullopt;
        }
    }
    return result;
}

template<std::floating_point T>
SphericalHarmonicsL2<T> RotateSphericalHarmonicsL2(
    const SphericalHarmonicsL2<T>& coefficients, const DenseMatrix<T, 3>& rotation)
{
    const auto linear = DenseMultiply(rotation, DenseVector<T, 3>{coefficients[3], coefficients[1], coefficients[2]});
    const T c20 = std::sqrt(T{5}) / (T{4} * std::sqrt(PiV<T>));
    const T c22 = std::sqrt(T{15}) / (T{4} * std::sqrt(PiV<T>));
    const T diagonal = c22 * coefficients[8];
    const T zonal = c20 * coefficients[6];
    const T xy = c22 * coefficients[4];
    const T yz = c22 * coefficients[5];
    const T xz = c22 * coefficients[7];
    // l=2 は単位球上のトレースゼロ二次形式です。基底の xy/yz/xz 項は対称行列の両側に分配します。
    const DenseMatrix<T, 3> quadratic{{{diagonal - zonal, xy, xz},
        {xy, -diagonal - zonal, yz}, {xz, yz, T{2} * zonal}}};
    const auto rotated = DenseMultiply(DenseMultiply(rotation, quadratic), DenseTranspose(rotation));
    return {coefficients[0], linear[1], linear[2], linear[0], rotated[0][1] / c22,
        rotated[1][2] / c22, rotated[2][2] / (T{2} * c20), rotated[0][2] / c22,
        (rotated[0][0] - rotated[1][1]) / (T{2} * c22)};
}

template<std::floating_point T>
SphericalHarmonicsL2<T> ConvolveSphericalHarmonicsL2(
    const SphericalHarmonicsL2<T>& coefficients, const std::array<T, 3>& zonalKernel)
{
    auto result = coefficients;
    for (std::size_t band = 0; band < 3; ++band)
    {
        const T gain = std::sqrt(T{4} * PiV<T> / static_cast<T>(2 * band + 1)) * zonalKernel[band];
        for (std::size_t i = band * band; i < (band + 1) * (band + 1); ++i)
        {
            result[i] *= gain;
        }
    }
    return result;
}
}
