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
// 絶対誤差または相対誤差の許容範囲内か判定します。同符号の無限大は等しく、NaN は不一致です。
template <std::floating_point T>
[[nodiscard]] inline bool NearlyEqual(T a, T b, T absoluteTolerance, T relativeTolerance) noexcept;

// x の絶対値が非負の有限許容誤差 tolerance 以下か判定します。
template <std::floating_point T>
[[nodiscard]] inline bool NearlyZero(T x, T tolerance) noexcept;

// 実測値 actual と参照値 reference の差の絶対値を返します。
template <std::floating_point T>
[[nodiscard]] inline T AbsoluteError(T actual, T reference) noexcept;

// 参照値の大きさに対する絶対誤差の比を返します。参照値がゼロの場合は一致なら0、不一致なら原則無限大です。
template <std::floating_point T>
[[nodiscard]] inline T RelativeError(T actual, T reference) noexcept;

// 絶対値方向の隣接表現可能値との間隔を返します。最大有限値では直前との差、非有限値では NaN です。
template <std::floating_point T>
[[nodiscard]] inline T Ulp(T x) noexcept;

// x が NaN でも無限大でもない有限値か判定します。
template <std::floating_point T>
[[nodiscard]] inline bool IsFinite(T x) noexcept;

// x が NaN か判定します。
template <std::floating_point T>
[[nodiscard]] inline bool IsNaN(T x) noexcept;

// x が正または負の無限大か判定します。
template <std::floating_point T>
[[nodiscard]] inline bool IsInf(T x) noexcept;

// x が正規化浮動小数点数か判定します。ゼロ・非正規化数・非有限値は false です。
template <std::floating_point T>
[[nodiscard]] inline bool IsNormal(T x) noexcept;

// a/b を計算し、非有限入力・ゼロ除算・非有限結果の場合は fallback を返します。
template <std::floating_point T>
[[nodiscard]] inline T SafeDivide(T a, T b, T fallback = T{0}) noexcept;

// x の逆数を安全に計算し、無効入力や非有限結果では fallback を返します。
template <std::floating_point T>
[[nodiscard]] inline T SafeReciprocal(T x, T fallback = T{0}) noexcept;

// 有限かつ非負の x の平方根を返します。それ以外は fallback を返します。
template <std::floating_point T>
[[nodiscard]] inline T SafeSqrt(T x, T fallback = T{0}) noexcept;

// x から toward 方向へ1つ隣の表現可能値を返します。同値なら toward を返します。
template <std::floating_point T>
[[nodiscard]] inline T NextAfter(T x, T toward) noexcept;

// 加算で失われた下位桁を補償する Kahan 法で配列の合計を計算します。
template <std::floating_point T>
[[nodiscard]] inline T KahanSum(std::span<const T> values) noexcept;

// 加数と累積値の大小も考慮して丸め誤差を補償する Neumaier 法で合計を計算します。
template <std::floating_point T>
[[nodiscard]] inline T NeumaierSum(std::span<const T> values) noexcept;

template <typename T>
concept UlpFloat = (std::same_as<T, float> && sizeof(T) == 4 && std::numeric_limits<T>::is_iec559) || (std::same_as<T, double> && sizeof(T) == 8 && std::numeric_limits<T>::is_iec559);

// 有限値のみ。±0 は同一、NaN/Inf は nullopt。
// 2つの有限浮動小数点値の間にある表現可能値のステップ数を返します。
template <UlpFloat T>
[[nodiscard]] inline std::optional<std::uint64_t> UlpDistance(T a, T b) noexcept;

}

#include "Raven/Math/MathNumeric.inl"
