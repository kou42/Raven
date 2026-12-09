#pragma once

#include "Raven/Math/MathConstants.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>

namespace Raven::math
{

// 既存 NearlyEqual(float,float,float) は維持し、4引数で絶対・相対誤差を指定します。
// Safe 系は非有限入力・ゼロ除算・非有限結果を fallback に置換します。
// 補償和は有限入力・有限中間演算、再結合を行わない浮動小数点設定が前提です。
template <std::floating_point T>
[[nodiscard]] inline bool NearlyEqual(T a, T b, T absoluteTolerance, T relativeTolerance) noexcept;

template <std::floating_point T>
[[nodiscard]] inline bool NearlyZero(T x, T tolerance) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T AbsoluteError(T actual, T reference) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T RelativeError(T actual, T reference) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T Ulp(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline bool IsFinite(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline bool IsNaN(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline bool IsInf(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline bool IsNormal(T x) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T SafeDivide(T a, T b, T fallback = T{0}) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T SafeReciprocal(T x, T fallback = T{0}) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T SafeSqrt(T x, T fallback = T{0}) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T NextAfter(T x, T toward) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T KahanSum(std::span<const T> values) noexcept;

template <std::floating_point T>
[[nodiscard]] inline T NeumaierSum(std::span<const T> values) noexcept;

template <typename T>
concept UlpFloat = (std::same_as<T, float> && sizeof(T) == 4 && std::numeric_limits<T>::is_iec559) || (std::same_as<T, double> && sizeof(T) == 8 && std::numeric_limits<T>::is_iec559);

// 有限値のみ。±0 は同一、NaN/Inf は nullopt。
template <UlpFloat T>
[[nodiscard]] inline std::optional<std::uint64_t> UlpDistance(T a, T b) noexcept;

}

#include "Raven/Math/MathNumeric.inl"
