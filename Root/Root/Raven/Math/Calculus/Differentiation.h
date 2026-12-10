#pragma once
#include <concepts>
#include <cmath>
#include <limits>
#include <cstddef>
namespace Raven::math
{
// 前進差分 O(h)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateForward(F&& f, T x, T h);

// 後退差分 O(h)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateBackward(F&& f, T x, T h);

// 中心差分 O(h²)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateCentral(F&& f, T x, T h);

// 5点中心差分 O(h⁴)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateFivePoint(F&& f, T x, T h);

// 2階中心差分 O(h²)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateSecond(F&& f, T x, T h);

// 2階5点差分 O(h⁴)。無効な刻み幅・分割数は NaN を返します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateSecondFivePoint(F&& f, T x, T h);
// 任意階の中心差分を再帰的に評価します。評価回数は指数的に増えるため16階までに制限します。
template<class F, std::floating_point T>
[[nodiscard]] T DifferentiateNth(F&& f, T x, T h, unsigned order);
}
#include "Raven/Math/Calculus/Differentiation.inl"
