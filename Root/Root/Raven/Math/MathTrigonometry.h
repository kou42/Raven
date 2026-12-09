#pragma once

#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <cmath>

namespace Raven::math
{

// 同一角度の正弦・余弦の結果。
template <std::floating_point T>
struct SinCosResult
{
    T m_Sin;
    T m_Cos;
};

// ラジアン角の正弦を返します。
template <std::floating_point T>
[[nodiscard]] inline T Sin(T x) noexcept;

// ラジアン角の余弦を返します。
template <std::floating_point T>
[[nodiscard]] inline T Cos(T x) noexcept;

// ラジアン角の正接を返します。
template <std::floating_point T>
[[nodiscard]] inline T Tan(T x) noexcept;

// 逆正弦をラジアンで返します。定義域は [-1,1] です。
template <std::floating_point T>
[[nodiscard]] inline T Asin(T x) noexcept;

// 逆余弦をラジアンで返します。定義域は [-1,1] です。
template <std::floating_point T>
[[nodiscard]] inline T Acos(T x) noexcept;

// 逆正接をラジアンで返します。
template <std::floating_point T>
[[nodiscard]] inline T Atan(T x) noexcept;

// 座標 (x,y) の偏角を象限を考慮してラジアンで返します。
template <std::floating_point T>
[[nodiscard]] inline T Atan2(T y, T x) noexcept;

// 同じラジアン角の正弦と余弦をまとめて返します。
template <std::floating_point T>
[[nodiscard]] inline SinCosResult<T> SinCos(T x) noexcept;

// 有限入力を [-1,1] に制限して逆正弦を返します。非有限入力は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T SafeAsin(T x) noexcept;

// 有限入力を [-1,1] に制限して逆余弦を返します。非有限入力は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T SafeAcos(T x) noexcept;

// sin(πx) を周期縮約して計算します。整数・半整数は厳密な値を返します。
template <std::floating_point T>
[[nodiscard]] inline T SinPi(T x) noexcept;

// cos(πx) を周期縮約して計算します。整数・半整数は厳密な値を返します。
template <std::floating_point T>
[[nodiscard]] inline T CosPi(T x) noexcept;

// 非正規化 sinc(x)=sin(x)/x を返します。ゼロでは連続極限1です。
template <std::floating_point T>
[[nodiscard]] inline T Sinc(T x) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathTrigonometry.inl"
