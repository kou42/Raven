#pragma once
#include "Raven/Math/MathScalar.h"
#include "Raven/Math/MathTrigonometry.h"
#include "Raven/Math/MathExponential.h"
#include <compare>
#include <concepts>
namespace Raven::math
{
// Hyper-Dual 数 a + b·ε₁ + c·ε₂ + d·ε₁ε₂（ε₁² = ε₂² = 0、ε₁ε₂ ≠ 0）です。
// x + ε₁·e_i + ε₂·e_j で評価すると m_E1E2 に ∂²f/∂x_i∂x_j が丸め誤差以外の打ち切り誤差なしで得られます。
// Nested Dual と同じ情報を持ちますが、成分を平坦に保持するため2階微分専用の軽量な表現です。
template<std::floating_point T> struct HyperDual
{
    T m_Value = 0;
    T m_E1 = 0;
    T m_E2 = 0;
    T m_E1E2 = 0;

    constexpr HyperDual() = default;

    // 定数として扱います（ε 成分は0）。
    template<Scalar TScalar>
    constexpr HyperDual(TScalar value) noexcept;

    constexpr HyperDual(T value, T e1, T e2, T e1e2) noexcept;
};

template<std::floating_point T>
[[nodiscard]] constexpr HyperDual<T> operator-(const HyperDual<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr HyperDual<T> operator+(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr HyperDual<T> operator-(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr HyperDual<T> operator*(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr HyperDual<T> operator/(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;

template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator+(const HyperDual<T>& a, TScalar b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator+(TScalar a, const HyperDual<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator-(const HyperDual<T>& a, TScalar b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator-(TScalar a, const HyperDual<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator*(const HyperDual<T>& a, TScalar b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator*(TScalar a, const HyperDual<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator/(const HyperDual<T>& a, TScalar b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr HyperDual<T> operator/(TScalar a, const HyperDual<T>& b) noexcept;

// 比較は関数値 m_Value だけで行います。
template<std::floating_point T>
[[nodiscard]] constexpr bool operator==(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr bool operator==(const HyperDual<T>& a, TScalar b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr std::partial_ordering operator<=>(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] constexpr std::partial_ordering operator<=>(const HyperDual<T>& a, TScalar b) noexcept;

// 初等関数です。定義域・微分不可能点の契約は Dual の同名関数と同じです。
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Sin(const HyperDual<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Cos(const HyperDual<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Tan(const HyperDual<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Exp(const HyperDual<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Log(const HyperDual<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Sqrt(const HyperDual<T>& a) noexcept;
template<std::floating_point T, Scalar TScalar>
[[nodiscard]] HyperDual<T> Pow(const HyperDual<T>& a, TScalar exponent) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Pow(const HyperDual<T>& a, const HyperDual<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] HyperDual<T> Abs(const HyperDual<T>& a) noexcept;
}
#include "Raven/Math/AutomaticDifferentiation/HyperDual.inl"
