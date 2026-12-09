#pragma once

#include "Raven/Math/MathRounding.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Raven::math
{

// 度数をラジアンに変換します。既存 float 非テンプレート版は維持します。
template <std::floating_point T>
[[nodiscard]] constexpr T ToRadians(T degrees) noexcept;

// ラジアンを度数に変換します。既存 float 非テンプレート版は維持します。
template <std::floating_point T>
[[nodiscard]] constexpr T ToDegrees(T radians) noexcept;

// ラジアン角を [-π,π) に正規化します。非有限値は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T NormalizeAngleSigned(T angle) noexcept;

// ラジアン角を [0,2π) に正規化します。
template <std::floating_point T>
[[nodiscard]] inline T NormalizeAnglePositive(T angle) noexcept;

// from から to への最短符号付き角度差を返します。半周の同距離時は -π です。
template <std::floating_point T>
[[nodiscard]] inline T DeltaAngle(T from, T to) noexcept;

// 最短回転方向に線形補間・外挿します。結果は正規化しません。
template <std::floating_point T>
[[nodiscard]] inline T LerpAngle(T from, T to, T t) noexcept;

// 補間係数を [0,1] に制限して最短回転方向に補間します。
template <std::floating_point T>
[[nodiscard]] inline T LerpAngleClamped(T from, T to, T t) noexcept;

// 最大角度変化 maxDelta（非負有限）以内で最短方向へ移動します。無効入力は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T MoveTowardsAngle(T from, T to, T maxDelta) noexcept;

// 前回の連続角に最も近い angle の等価角を返し、周期境界の飛びを抑えます。
template <std::floating_point T>
[[nodiscard]] inline T UnwrapAngle(T previous, T angle) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathAngle.inl"
