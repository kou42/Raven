#pragma once

#include "Raven/Math/MathConstants.h"
#include <cmath>

namespace Raven::math
{

// Frac は x-floor(x)。周期・step は有限かつ正、無効入力は NaN。
// Wrap は [low, high)、PingPong は [0,length]。Snap/Quantize は最近接格子値（中間値はゼロから遠い側）。
// 有限入力でも表現不能な結果は浮動小数点の overflow 契約に従います。
// x 以下の最大の整数値を浮動小数点型で返します。
template <std::floating_point T>
[[nodiscard]] inline T Floor(T x) noexcept;

// x 以上の最小の整数値を浮動小数点型で返します。
template <std::floating_point T>
[[nodiscard]] inline T Ceil(T x) noexcept;

// 最近接整数値へ丸めます。中間値はゼロから遠い側へ丸めます。
template <std::floating_point T>
[[nodiscard]] inline T Round(T x) noexcept;

// 小数部分をゼロ方向へ切り捨てます。
template <std::floating_point T>
[[nodiscard]] inline T Trunc(T x) noexcept;

// x から floor(x) を引いた小数部分を返します。
template <std::floating_point T>
[[nodiscard]] inline T Frac(T x) noexcept;

// ゼロ方向へ丸めた商に対応する剰余を返します。非ゼロの結果は x と同符号です。
template <std::floating_point T>
[[nodiscard]] inline T Fmod(T x, T y) noexcept;

// 正の有限周期 period に対する非負剰余を返します。無効入力は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T PositiveMod(T x, T period) noexcept;

// x を半開区間 [low, high) へ周期的に写像します。無効な範囲は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T Wrap(T x, T low, T high) noexcept;

// x を周期 period で繰り返し、[0, period) に写像します。
template <std::floating_point T>
[[nodiscard]] inline T Repeat(T x, T period) noexcept;

// x を周期 2*length の往復運動として [0, length] に写像します。
template <std::floating_point T>
[[nodiscard]] inline T PingPong(T x, T length) noexcept;

// x を step 間隔の最近接格子値に丸めます。中間値はゼロから遠い側です。
template <std::floating_point T>
[[nodiscard]] inline T Snap(T x, T step) noexcept;

// x を step 間隔の離散値に量子化します。現在は Snap と同じ丸め規則です。
template <std::floating_point T>
[[nodiscard]] inline T Quantize(T x, T step) noexcept;

}

#include "Raven/Math/MathRounding.inl"
