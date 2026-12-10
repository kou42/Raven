#pragma once
#include "Raven/Math/Noise/GradientNoise.h"
#include <limits>
namespace Raven::math
{
template<std::floating_point T>
T TileablePerlinNoise(T x, T y, std::int32_t periodX, std::int32_t periodY, std::uint32_t seed)
{
    return detail::PerlinNoise2D(x, y, seed, periodX, periodY).m_Value;
}

template<std::floating_point T>
T TileablePerlinNoise(T x, T y, T z, std::int32_t periodX, std::int32_t periodY, std::int32_t periodZ, std::uint32_t seed)
{
    return detail::PerlinNoise3D(x, y, z, seed, periodX, periodY, periodZ).m_Value;
}

template<std::floating_point T>
T TileableFbm(T x, T y, std::int32_t periodX, std::int32_t periodY, std::uint32_t octaves, T gain, std::uint32_t seed)
{
    T sum = 0;
    T amplitudeSum = 0;
    T amplitude = 1;
    std::int64_t frequency = 1;
    for (std::uint32_t octave = 0; octave < octaves; ++octave)
    {
        const std::int64_t scaledPeriodX = static_cast<std::int64_t>(periodX) * frequency;
        const std::int64_t scaledPeriodY = static_cast<std::int64_t>(periodY) * frequency;
        if (scaledPeriodX > std::numeric_limits<std::int32_t>::max() || scaledPeriodY > std::numeric_limits<std::int32_t>::max())
        {
            break;
        }
        const T scale = static_cast<T>(frequency);
        sum += amplitude * detail::PerlinNoise2D(x * scale, y * scale, seed, static_cast<std::int32_t>(scaledPeriodX), static_cast<std::int32_t>(scaledPeriodY)).m_Value;
        amplitudeSum += amplitude;
        amplitude *= gain;
        frequency *= 2;
    }
    if (amplitudeSum <= 0)
    {
        return 0;
    }
    return sum / amplitudeSum;
}
}
