#pragma once

#include "Raven/Math/Rotation/QuaternionOperations.h"

#include <cmath>
#include <limits>
#include <numbers>

namespace Raven::math::lie
{
namespace detail
{
template<std::floating_point T, std::size_t N>
bool IsFinite(const Vector<T, N>& vector)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (std::isfinite(vector[i]) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::floating_point T, std::size_t Rows, std::size_t Cols>
bool IsFinite(const Matrix<T, Rows, Cols>& matrix)
{
    for (const auto& row : matrix.m)
    {
        for (const T value : row)
        {
            if (std::isfinite(value) == false)
            {
                return false;
            }
        }
    }
    return true;
}
}

template<std::floating_point T>
constexpr Matrix<T, 2> SO2Hat(T angle)
{
    return {0, -angle, angle, 0};
}

template<std::floating_point T>
constexpr T SO2Vee(const Matrix<T, 2>& skew)
{
    return skew.m[1][0];
}

template<std::floating_point T>
constexpr Matrix<T, 3> SO3Hat(const Vector<T, 3>& angular)
{
    return {
        0, -angular.z, angular.y,
        angular.z, 0, -angular.x,
        -angular.y, angular.x, 0
    };
}

template<std::floating_point T>
constexpr Vector<T, 3> SO3Vee(const Matrix<T, 3>& skew)
{
    return {skew.m[2][1], skew.m[0][2], skew.m[1][0]};
}

template<std::floating_point T>
std::optional<Matrix<T, 2>> SO2Exp(T angle)
{
    if (std::isfinite(angle) == false)
    {
        return std::nullopt;
    }
    const T sine = std::sin(angle);
    const T cosine = std::cos(angle);
    return Matrix<T, 2>{cosine, -sine, sine, cosine};
}

template<std::floating_point T>
std::optional<T> SO2Log(const Matrix<T, 2>& rotation)
{
    if (detail::IsFinite(rotation) == false)
    {
        return std::nullopt;
    }
    constexpr T tolerance = T{64} * std::numeric_limits<T>::epsilon();
    const T cosine = rotation.m[0][0];
    const T sine = rotation.m[1][0];
    if (std::abs(std::hypot(cosine, sine) - T{1}) > tolerance ||
        std::abs(rotation.m[1][1] - cosine) > tolerance ||
        std::abs(rotation.m[0][1] + sine) > tolerance)
    {
        return std::nullopt;
    }
    const T angle = std::atan2(sine, cosine);
    return angle <= -std::numbers::pi_v<T> ? std::numbers::pi_v<T> : angle;
}

template<std::floating_point T>
std::optional<Quaternion<T>> SO3Exp(const Vector<T, 3>& angular)
{
    return QuaternionExp(angular * T{0.5});
}

template<std::floating_point T>
std::optional<Vector<T, 3>> SO3Log(const Quaternion<T>& rotation)
{
    const auto halfAngle = QuaternionLog(rotation);
    if (halfAngle.has_value() == false)
    {
        return std::nullopt;
    }
    return *halfAngle * T{2};
}
}
