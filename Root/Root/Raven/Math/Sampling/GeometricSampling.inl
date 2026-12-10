#pragma once
#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <cmath>
namespace Raven::math
{
template<std::floating_point T>
DenseVector<T, 2> SampleUniformDisk(const DenseVector<T, 2>& u)
{
    // [0,1)² を [-1,1)² へ移し、正方形の同心の正方形を円板の同心円へ写します。
    const T x = T(2) * u[0] - T(1);
    const T y = T(2) * u[1] - T(1);
    if (x == 0 && y == 0)
    {
        return DenseVector<T, 2>{0, 0};
    }
    T radius = 0;
    T theta = 0;
    if (std::abs(x) > std::abs(y))
    {
        radius = x;
        theta = QuarterPiV<T> * (y / x);
    }
    else
    {
        radius = y;
        theta = HalfPiV<T> - QuarterPiV<T> * (x / y);
    }
    return DenseVector<T, 2>{radius * std::cos(theta), radius * std::sin(theta)};
}

template<std::floating_point T>
T PdfUniformDisk()
{
    return InvPiV<T>;
}

template<std::floating_point T>
DenseVector<T, 3> SampleUniformSphere(const DenseVector<T, 2>& u)
{
    const T z = T(1) - T(2) * u[0];
    const T radius = std::sqrt(std::max(T(0), T(1) - z * z));
    const T phi = TwoPiV<T> * u[1];
    return DenseVector<T, 3>{radius * std::cos(phi), radius * std::sin(phi), z};
}

template<std::floating_point T>
T PdfUniformSphere()
{
    return InvPiV<T> / T(4);
}

template<std::floating_point T>
DenseVector<T, 3> SampleUniformHemisphere(const DenseVector<T, 2>& u)
{
    const T z = u[0];
    const T radius = std::sqrt(std::max(T(0), T(1) - z * z));
    const T phi = TwoPiV<T> * u[1];
    return DenseVector<T, 3>{radius * std::cos(phi), radius * std::sin(phi), z};
}

template<std::floating_point T>
T PdfUniformHemisphere()
{
    return InvTwoPiV<T>;
}

template<std::floating_point T>
DenseVector<T, 3> SampleCosineHemisphere(const DenseVector<T, 2>& u)
{
    const DenseVector<T, 2> disk = SampleUniformDisk(u);
    // 円板上の点を真上へ持ち上げると、投影面積の一様性から cosθ/π の密度になります。
    const T z = std::sqrt(std::max(T(0), T(1) - disk[0] * disk[0] - disk[1] * disk[1]));
    return DenseVector<T, 3>{disk[0], disk[1], z};
}

template<std::floating_point T>
T PdfCosineHemisphere(T cosTheta)
{
    if (cosTheta <= 0)
    {
        return 0;
    }
    return cosTheta * InvPiV<T>;
}

template<std::floating_point T>
DenseVector<T, 3> SampleUniformTriangleBarycentric(const DenseVector<T, 2>& u)
{
    const T rootU = std::sqrt(u[0]);
    const T b0 = T(1) - rootU;
    const T b1 = u[1] * rootU;
    return DenseVector<T, 3>{b0, b1, T(1) - b0 - b1};
}

template<std::floating_point T, std::size_t N>
DenseVector<T, N> SampleUniformTriangle(const DenseVector<T, N>& a, const DenseVector<T, N>& b, const DenseVector<T, N>& c, const DenseVector<T, 2>& u)
{
    const DenseVector<T, 3> weights = SampleUniformTriangleBarycentric(u);
    DenseVector<T, N> point{};
    for (std::size_t i = 0; i < N; ++i)
    {
        point[i] = weights[0] * a[i] + weights[1] * b[i] + weights[2] * c[i];
    }
    return point;
}

template<std::floating_point T>
T PdfUniformTriangle(T area)
{
    if (area <= 0)
    {
        return 0;
    }
    return T(1) / area;
}
}
