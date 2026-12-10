#pragma once
#include <concepts>
#include <cmath>
#include <limits>
#include <cstddef>
namespace Raven::math
{
// 左端矩形則 O(h)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateRectangle(F&& f, T a, T b, std::size_t n);

// 中点則 O(h²)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateMidpoint(F&& f, T a, T b, std::size_t n);

// 台形則 O(h²)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateTrapezoidal(F&& f, T a, T b, std::size_t n);

// Simpson則 O(h⁴)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateSimpson(F&& f, T a, T b, std::size_t n);

// Simpson 3/8則 O(h⁴)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateSimpson38(F&& f, T a, T b, std::size_t n);

// Boole則 O(h⁶)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T IntegrateBoole(F&& f, T a, T b, std::size_t n);
}
#include "Raven/Math/Calculus/Integration.inl"
