#pragma once
#include "Raven/Math/Noise/GradientNoise.h"
#include "Raven/Math/Noise/NoiseHash.h"
#include <cmath>
#include <limits>
namespace Raven::math
{
namespace detail
{
// ハッシュ値を [0, 1) の実数へ写します（上位24bitを使うため float でも 1 になりません）。
template<std::floating_point T>
T NoiseUnitFromHash(std::uint32_t hash)
{
    return static_cast<T>(hash >> 8) * static_cast<T>(0x1.0p-24);
}

template<std::floating_point T>
void InsertWorleyDistance(WorleyResult<T>& result, T squaredDistance)
{
    if (squaredDistance < result.m_F1)
    {
        result.m_F2 = result.m_F1;
        result.m_F1 = squaredDistance;
    }
    else if (squaredDistance < result.m_F2)
    {
        result.m_F2 = squaredDistance;
    }
}
}

template<std::floating_point T>
WorleyResult<T> WorleyNoise(T x, T y, std::uint32_t seed)
{
    const T floorX = std::floor(x);
    const T floorY = std::floor(y);
    const std::int64_t baseX = static_cast<std::int64_t>(floorX);
    const std::int64_t baseY = static_cast<std::int64_t>(floorY);
    // 比較は距離の二乗で行い、最後に平方根を取ります。
    WorleyResult<T> result{std::numeric_limits<T>::max(), std::numeric_limits<T>::max()};
    for (std::int64_t offsetY = -2; offsetY <= 2; ++offsetY)
    {
        for (std::int64_t offsetX = -2; offsetX <= 2; ++offsetX)
        {
            const std::int32_t cellX = static_cast<std::int32_t>(baseX + offsetX);
            const std::int32_t cellY = static_cast<std::int32_t>(baseY + offsetY);
            const std::uint32_t hash = NoiseHash(cellX, cellY, seed);
            // 同じハッシュを2回攪拌して x, y 成分を作ります。
            const T featureX = floorX + static_cast<T>(offsetX) + detail::NoiseUnitFromHash<T>(hash);
            const T featureY = floorY + static_cast<T>(offsetY) + detail::NoiseUnitFromHash<T>(NoiseMix32(hash));
            const T dx = featureX - x;
            const T dy = featureY - y;
            detail::InsertWorleyDistance(result, dx * dx + dy * dy);
        }
    }
    result.m_F1 = std::sqrt(result.m_F1);
    result.m_F2 = std::sqrt(result.m_F2);
    return result;
}

template<std::floating_point T>
WorleyResult<T> WorleyNoise(T x, T y, T z, std::uint32_t seed)
{
    const T floorX = std::floor(x);
    const T floorY = std::floor(y);
    const T floorZ = std::floor(z);
    const std::int64_t baseX = static_cast<std::int64_t>(floorX);
    const std::int64_t baseY = static_cast<std::int64_t>(floorY);
    const std::int64_t baseZ = static_cast<std::int64_t>(floorZ);
    WorleyResult<T> result{std::numeric_limits<T>::max(), std::numeric_limits<T>::max()};
    for (std::int64_t offsetZ = -2; offsetZ <= 2; ++offsetZ)
    {
        for (std::int64_t offsetY = -2; offsetY <= 2; ++offsetY)
        {
            for (std::int64_t offsetX = -2; offsetX <= 2; ++offsetX)
            {
                const std::uint32_t hash = NoiseHash(static_cast<std::int32_t>(baseX + offsetX), static_cast<std::int32_t>(baseY + offsetY), static_cast<std::int32_t>(baseZ + offsetZ), seed);
                const std::uint32_t hashY = NoiseMix32(hash);
                const std::uint32_t hashZ = NoiseMix32(hashY);
                const T dx = floorX + static_cast<T>(offsetX) + detail::NoiseUnitFromHash<T>(hash) - x;
                const T dy = floorY + static_cast<T>(offsetY) + detail::NoiseUnitFromHash<T>(hashY) - y;
                const T dz = floorZ + static_cast<T>(offsetZ) + detail::NoiseUnitFromHash<T>(hashZ) - z;
                detail::InsertWorleyDistance(result, dx * dx + dy * dy + dz * dz);
            }
        }
    }
    result.m_F1 = std::sqrt(result.m_F1);
    result.m_F2 = std::sqrt(result.m_F2);
    return result;
}

template<std::floating_point T>
T ValueNoise(T x, T y, std::uint32_t seed)
{
    const T floorX = std::floor(x);
    const T floorY = std::floor(y);
    const std::int64_t baseX = static_cast<std::int64_t>(floorX);
    const std::int64_t baseY = static_cast<std::int64_t>(floorY);
    const T u = detail::NoiseFade(x - floorX);
    const T v = detail::NoiseFade(y - floorY);
    auto lattice = [&](std::int64_t offsetX, std::int64_t offsetY)
    {
        const std::uint32_t hash = NoiseHash(static_cast<std::int32_t>(baseX + offsetX), static_cast<std::int32_t>(baseY + offsetY), seed);
        return T(2) * detail::NoiseUnitFromHash<T>(hash) - T(1);
    };
    const T bottom = lattice(0, 0) + u * (lattice(1, 0) - lattice(0, 0));
    const T top = lattice(0, 1) + u * (lattice(1, 1) - lattice(0, 1));
    return bottom + v * (top - bottom);
}

template<std::floating_point T>
T ValueNoise(T x, T y, T z, std::uint32_t seed)
{
    const T floorX = std::floor(x);
    const T floorY = std::floor(y);
    const T floorZ = std::floor(z);
    const std::int64_t baseX = static_cast<std::int64_t>(floorX);
    const std::int64_t baseY = static_cast<std::int64_t>(floorY);
    const std::int64_t baseZ = static_cast<std::int64_t>(floorZ);
    const T u = detail::NoiseFade(x - floorX);
    const T v = detail::NoiseFade(y - floorY);
    const T w = detail::NoiseFade(z - floorZ);
    auto lattice = [&](std::int64_t offsetX, std::int64_t offsetY, std::int64_t offsetZ)
    {
        const std::uint32_t hash = NoiseHash(static_cast<std::int32_t>(baseX + offsetX), static_cast<std::int32_t>(baseY + offsetY), static_cast<std::int32_t>(baseZ + offsetZ), seed);
        return T(2) * detail::NoiseUnitFromHash<T>(hash) - T(1);
    };
    auto plane = [&](std::int64_t offsetZ)
    {
        const T bottom = lattice(0, 0, offsetZ) + u * (lattice(1, 0, offsetZ) - lattice(0, 0, offsetZ));
        const T top = lattice(0, 1, offsetZ) + u * (lattice(1, 1, offsetZ) - lattice(0, 1, offsetZ));
        return bottom + v * (top - bottom);
    };
    const T nearPlane = plane(0);
    return nearPlane + w * (plane(1) - nearPlane);
}
}
