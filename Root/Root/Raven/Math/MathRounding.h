#pragma once

#include "Raven/Math/MathConstants.h"
#include <cmath>

namespace Raven::math
{

// Frac は x-floor(x)。周期・step は有限かつ正、無効入力は NaN。
// Wrap は [low, high)、PingPong は [0,length]。Snap/Quantize は最近接格子値（中間値はゼロから遠い側）。
// 有限入力でも表現不能な結果は浮動小数点の overflow 契約に従います。
template <std::floating_point T>
[[nodiscard]] inline T Floor(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Ceil(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Round(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Trunc(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Frac(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Fmod(T x, T y) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T PositiveMod(T x, T period) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Wrap(T x, T low, T high) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Repeat(T x, T period) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T PingPong(T x, T length) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Snap(T x, T step) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Quantize(T x, T step) noexcept;

}

#include "Raven/Math/MathRounding.inl"
