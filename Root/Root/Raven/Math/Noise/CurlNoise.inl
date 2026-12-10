#pragma once
#include "Raven/Math/Noise/GradientNoise.h"
namespace Raven::math
{
template<std::floating_point T>
DenseVector<T, 2> PerlinCurlNoise(T x, T y, std::uint32_t seed)
{
    const NoiseSample<T, 2> potential = PerlinNoiseWithGradient(x, y, seed);
    return DenseVector<T, 2>{potential.m_Gradient[1], -potential.m_Gradient[0]};
}

template<std::floating_point T>
DenseVector<T, 3> PerlinCurlNoise(T x, T y, T z, std::uint32_t seed)
{
    const DenseVector<T, 3> g1 = PerlinNoiseWithGradient(x, y, z, seed).m_Gradient;
    const DenseVector<T, 3> g2 = PerlinNoiseWithGradient(x, y, z, seed + 1).m_Gradient;
    const DenseVector<T, 3> g3 = PerlinNoiseWithGradient(x, y, z, seed + 2).m_Gradient;
    // ∇×ψ = (∂ψ₃/∂y - ∂ψ₂/∂z, ∂ψ₁/∂z - ∂ψ₃/∂x, ∂ψ₂/∂x - ∂ψ₁/∂y)
    return DenseVector<T, 3>{g3[1] - g2[2], g1[2] - g3[0], g2[0] - g1[1]};
}

template<std::floating_point T, class F>
DenseVector<T, 2> CurlNoise(F&& potential, T x, T y, T h)
{
    if ((h > 0) == false)
    {
        return DenseVector<T, 2>{};
    }
    const T inverse = T(1) / (T(2) * h);
    const T dPsiDx = (static_cast<T>(potential(x + h, y)) - static_cast<T>(potential(x - h, y))) * inverse;
    const T dPsiDy = (static_cast<T>(potential(x, y + h)) - static_cast<T>(potential(x, y - h))) * inverse;
    return DenseVector<T, 2>{dPsiDy, -dPsiDx};
}

template<std::floating_point T, class F>
DenseVector<T, 3> CurlNoise(F&& potential, T x, T y, T z, T h)
{
    if ((h > 0) == false)
    {
        return DenseVector<T, 3>{};
    }
    const T inverse = T(1) / (T(2) * h);
    const DenseVector<T, 3> plusX = potential(x + h, y, z);
    const DenseVector<T, 3> minusX = potential(x - h, y, z);
    const DenseVector<T, 3> plusY = potential(x, y + h, z);
    const DenseVector<T, 3> minusY = potential(x, y - h, z);
    const DenseVector<T, 3> plusZ = potential(x, y, z + h);
    const DenseVector<T, 3> minusZ = potential(x, y, z - h);
    return DenseVector<T, 3>{((plusY[2] - minusY[2]) - (plusZ[1] - minusZ[1])) * inverse, ((plusZ[0] - minusZ[0]) - (plusX[2] - minusX[2])) * inverse, ((plusX[1] - minusX[1]) - (plusY[0] - minusY[0])) * inverse};
}
}
