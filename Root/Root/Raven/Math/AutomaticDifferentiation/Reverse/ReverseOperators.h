#pragma once
#include "Raven/Math/AutomaticDifferentiation/Reverse/Tape.h"
#include "Raven/Math/MathScalar.h"
#include "Raven/Math/MathTrigonometry.h"
#include "Raven/Math/MathExponential.h"
#include <compare>
namespace Raven::math
{
// Variable の演算と初等関数です。各演算は結果の値と局所偏微分を被演算子の Tape へ1ノードとして記録します。
// 被演算子が無効、または別の Tape のものなら、結果は無効なハンドル（値 NaN）になり、以降の演算にも伝播します。
// 定義域・微分不可能点の契約は Dual の同名関数と同じです（Sqrt(0) の微分は +∞、Abs(0) の微分は0）。

template<std::floating_point T>
[[nodiscard]] Variable<T> operator+(const Variable<T>& a);
template<std::floating_point T>
[[nodiscard]] Variable<T> operator-(const Variable<T>& a);

template<std::floating_point T>
[[nodiscard]] Variable<T> operator+(const Variable<T>& a, const Variable<T>& b);
template<std::floating_point T>
[[nodiscard]] Variable<T> operator-(const Variable<T>& a, const Variable<T>& b);
template<std::floating_point T>
[[nodiscard]] Variable<T> operator*(const Variable<T>& a, const Variable<T>& b);
template<std::floating_point T>
[[nodiscard]] Variable<T> operator/(const Variable<T>& a, const Variable<T>& b);

// 定数との演算は定数側をノードにせず、1項ノードとして記録します。
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator+(const Variable<T>& a, TScalar b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator+(TScalar a, const Variable<T>& b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator-(const Variable<T>& a, TScalar b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator-(TScalar a, const Variable<T>& b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator*(const Variable<T>& a, TScalar b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator*(TScalar a, const Variable<T>& b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator/(const Variable<T>& a, TScalar b);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> operator/(TScalar a, const Variable<T>& b);

// 比較は値だけで行い、ノードを記録しません。
template<std::floating_point T>
[[nodiscard]] bool operator==(const Variable<T>& a, const Variable<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] bool operator==(const Variable<T>& a, TScalar b) noexcept;
template<std::floating_point T>
[[nodiscard]] std::partial_ordering operator<=>(const Variable<T>& a, const Variable<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] std::partial_ordering operator<=>(const Variable<T>& a, TScalar b) noexcept;

template<std::floating_point T>
[[nodiscard]] Variable<T> Sin(const Variable<T>& a);
template<std::floating_point T>
[[nodiscard]] Variable<T> Cos(const Variable<T>& a);
template<std::floating_point T>
[[nodiscard]] Variable<T> Tan(const Variable<T>& a);
template<std::floating_point T>
[[nodiscard]] Variable<T> Exp(const Variable<T>& a);
template<std::floating_point T>
[[nodiscard]] Variable<T> Log(const Variable<T>& a);
template<std::floating_point T>
[[nodiscard]] Variable<T> Sqrt(const Variable<T>& a);
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] Variable<T> Pow(const Variable<T>& a, TScalar exponent);
// a^b = exp(b·log a) です。a > 0 を前提とします。
template<std::floating_point T>
[[nodiscard]] Variable<T> Pow(const Variable<T>& a, const Variable<T>& b);
template<std::floating_point T>
[[nodiscard]] Variable<T> Abs(const Variable<T>& a);
}
#include "Raven/Math/AutomaticDifferentiation/Reverse/ReverseOperators.inl"
