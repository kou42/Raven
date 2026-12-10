#pragma once
#include <cmath>
namespace Raven::math
{
namespace detail
{
// オクターブごとの値を transform で変換して振幅付きで足し、振幅の総和で割ります。sample(frequency) はその周波数のノイズ値です。
template<std::floating_point T, class TSample, class TTransform>
T AccumulateOctaves(const FractalSettings<T>& settings, TSample&& sample, TTransform&& transform)
{
    T sum = 0;
    T amplitudeSum = 0;
    T amplitude = 1;
    T frequency = 1;
    for (std::uint32_t octave = 0; octave < settings.m_Octaves; ++octave)
    {
        sum += amplitude * transform(sample(frequency));
        amplitudeSum += amplitude;
        amplitude *= settings.m_Gain;
        frequency *= settings.m_Lacunarity;
    }
    if (amplitudeSum <= 0)
    {
        return 0;
    }
    return sum / amplitudeSum;
}

// DomainWarp の成分ごとのオフセットです（ノイズ場を無相関にするための任意の非整数値）。
template<std::floating_point T>
inline constexpr T DomainWarpOffsetA = T(5.2);

template<std::floating_point T>
inline constexpr T DomainWarpOffsetB = T(1.3);

template<std::floating_point T>
inline constexpr T DomainWarpOffsetC = T(9.7);
}

template<std::floating_point T, class F>
T Fbm(F&& noise, T x, T y, const FractalSettings<T>& settings)
{
    return detail::AccumulateOctaves(settings, [&](T frequency) { return static_cast<T>(noise(x * frequency, y * frequency)); }, [](T value) { return value; });
}

template<std::floating_point T, class F>
T Fbm(F&& noise, T x, T y, T z, const FractalSettings<T>& settings)
{
    return detail::AccumulateOctaves(settings, [&](T frequency) { return static_cast<T>(noise(x * frequency, y * frequency, z * frequency)); }, [](T value) { return value; });
}

template<std::floating_point T, class F>
T Turbulence(F&& noise, T x, T y, const FractalSettings<T>& settings)
{
    return detail::AccumulateOctaves(settings, [&](T frequency) { return static_cast<T>(noise(x * frequency, y * frequency)); }, [](T value) { return std::abs(value); });
}

template<std::floating_point T, class F>
T Turbulence(F&& noise, T x, T y, T z, const FractalSettings<T>& settings)
{
    return detail::AccumulateOctaves(settings, [&](T frequency) { return static_cast<T>(noise(x * frequency, y * frequency, z * frequency)); }, [](T value) { return std::abs(value); });
}

template<std::floating_point T, class F>
T RidgedNoise(F&& noise, T x, T y, const FractalSettings<T>& settings)
{
    auto ridge = [](T value)
    {
        const T r = T(1) - std::abs(value);
        return r * r;
    };
    return detail::AccumulateOctaves(settings, [&](T frequency) { return static_cast<T>(noise(x * frequency, y * frequency)); }, ridge);
}

template<std::floating_point T, class F>
T RidgedNoise(F&& noise, T x, T y, T z, const FractalSettings<T>& settings)
{
    auto ridge = [](T value)
    {
        const T r = T(1) - std::abs(value);
        return r * r;
    };
    return detail::AccumulateOctaves(settings, [&](T frequency) { return static_cast<T>(noise(x * frequency, y * frequency, z * frequency)); }, ridge);
}

template<std::floating_point T, class F>
T DomainWarp(F&& noise, T x, T y, T strength)
{
    constexpr T A = detail::DomainWarpOffsetA<T>;
    constexpr T B = detail::DomainWarpOffsetB<T>;
    const T warpX = static_cast<T>(noise(x, y));
    const T warpY = static_cast<T>(noise(x + A, y + B));
    return static_cast<T>(noise(x + strength * warpX, y + strength * warpY));
}

template<std::floating_point T, class F>
T DomainWarp(F&& noise, T x, T y, T z, T strength)
{
    constexpr T A = detail::DomainWarpOffsetA<T>;
    constexpr T B = detail::DomainWarpOffsetB<T>;
    constexpr T C = detail::DomainWarpOffsetC<T>;
    const T warpX = static_cast<T>(noise(x, y, z));
    const T warpY = static_cast<T>(noise(x + A, y + B, z + C));
    const T warpZ = static_cast<T>(noise(x + C, y + A, z + B));
    return static_cast<T>(noise(x + strength * warpX, y + strength * warpY, z + strength * warpZ));
}
}
