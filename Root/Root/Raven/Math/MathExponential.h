#pragma once

#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <cmath>

namespace Raven::math
{

// 自然指数 e^x を返します。
template <std::floating_point T>
[[nodiscard]] inline T Exp(T x) noexcept;

// 2^x を返します。
template <std::floating_point T>
[[nodiscard]] inline T Exp2(T x) noexcept;

// e^x-1 をゼロ近傍でも安定に計算します。
template <std::floating_point T>
[[nodiscard]] inline T Expm1(T x) noexcept;

// 自然対数を返します。正値が定義域です。
template <std::floating_point T>
[[nodiscard]] inline T Log(T x) noexcept;

// 底2の対数を返します。正値が定義域です。
template <std::floating_point T>
[[nodiscard]] inline T Log2(T x) noexcept;

// 底10の対数を返します。正値が定義域です。
template <std::floating_point T>
[[nodiscard]] inline T Log10(T x) noexcept;

// log(1+x) をゼロ近傍でも安定に計算します。
template <std::floating_point T>
[[nodiscard]] inline T Log1p(T x) noexcept;

// 双曲線正弦を返します。
template <std::floating_point T>
[[nodiscard]] inline T Sinh(T x) noexcept;

// 双曲線余弦を返します。
template <std::floating_point T>
[[nodiscard]] inline T Cosh(T x) noexcept;

// 双曲線正接を返します。
template <std::floating_point T>
[[nodiscard]] inline T Tanh(T x) noexcept;

// 逆双曲線正弦を返します。
template <std::floating_point T>
[[nodiscard]] inline T Asinh(T x) noexcept;

// 逆双曲線余弦を返します。定義域は x>=1 です。
template <std::floating_point T>
[[nodiscard]] inline T Acosh(T x) noexcept;

// 逆双曲線正接を返します。定義域は -1<x<1 です。
template <std::floating_point T>
[[nodiscard]] inline T Atanh(T x) noexcept;

// 任意の有限な正の底（1を除く）の対数を返します。不正な底は NaN です。
template <std::floating_point T>
[[nodiscard]] inline T LogBase(T x, T base) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathExponential.inl"
