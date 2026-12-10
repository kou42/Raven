#pragma once
namespace Raven::math
{
template<std::floating_point T, class F>
DenseVector<T, 2> NoiseGradient(F&& noise, T x, T y, T h)
{
    if ((h > 0) == false)
    {
        return DenseVector<T, 2>{};
    }
    const T inverse = T(1) / (T(2) * h);
    return DenseVector<T, 2>{(static_cast<T>(noise(x + h, y)) - static_cast<T>(noise(x - h, y))) * inverse, (static_cast<T>(noise(x, y + h)) - static_cast<T>(noise(x, y - h))) * inverse};
}

template<std::floating_point T, class F>
DenseVector<T, 3> NoiseGradient(F&& noise, T x, T y, T z, T h)
{
    if ((h > 0) == false)
    {
        return DenseVector<T, 3>{};
    }
    const T inverse = T(1) / (T(2) * h);
    return DenseVector<T, 3>{(static_cast<T>(noise(x + h, y, z)) - static_cast<T>(noise(x - h, y, z))) * inverse, (static_cast<T>(noise(x, y + h, z)) - static_cast<T>(noise(x, y - h, z))) * inverse, (static_cast<T>(noise(x, y, z + h)) - static_cast<T>(noise(x, y, z - h))) * inverse};
}
}
