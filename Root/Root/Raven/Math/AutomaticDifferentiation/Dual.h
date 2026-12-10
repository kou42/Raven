#pragma once
#include "Raven/Math/MathScalar.h"
#include "Raven/Math/MathTrigonometry.h"
#include "Raven/Math/MathExponential.h"
#include <compare>
#include <concepts>
#include <limits>
namespace Raven::math
{
// 前進モード自動微分の二重数 a + b·ε（ε² = 0）です。
// m_Value が関数値、m_Derivative が方向微分（シード方向への微分係数）を表します。
// TValue は浮動小数点型、または入れ子の Dual（高階微分用、例: Dual<Dual<double>>）です。
// 微分対象の callable は、Dual を受け取れるよう汎用ラムダ等で書き、Raven::math の Sin/Cos/Exp/Log/Pow/Sqrt/Abs を使う必要があります。
// std::sin 等を直接呼ぶ関数や、値で分岐して別の式を選ぶ関数では、分岐した側の式の微分になります。
template<class TValue> struct Dual;

// Dual の入れ子を剥がした最内側の浮動小数点型です。
template<class TValue> struct DualTraits
{
    using Base = TValue;
};

template<class TValue> struct DualTraits<Dual<TValue>>
{
    using Base = typename DualTraits<TValue>::Base;
};

template<class TValue> struct Dual
{
    TValue m_Value{};
    TValue m_Derivative{};

    constexpr Dual() = default;

    // 定数（微分係数0）として扱います。暗黙変換を許し、式中のリテラルを自然に書けるようにします。
    template<Scalar TScalar>
    constexpr Dual(TScalar value) noexcept;

    constexpr Dual(const TValue& value, const TValue& derivative) noexcept;

    constexpr Dual& operator+=(const Dual& other) noexcept;
    constexpr Dual& operator-=(const Dual& other) noexcept;
    constexpr Dual& operator*=(const Dual& other) noexcept;
    constexpr Dual& operator/=(const Dual& other) noexcept;
};

// 入れ子の Dual からも最内側の関数値を取り出します。比較演算や分岐はこの値で行います。
template<class TValue>
[[nodiscard]] constexpr auto ValueOf(const TValue& value) noexcept;

template<class TValue>
[[nodiscard]] constexpr Dual<TValue> operator+(const Dual<TValue>& a) noexcept;
template<class TValue>
[[nodiscard]] constexpr Dual<TValue> operator-(const Dual<TValue>& a) noexcept;

template<class TValue>
[[nodiscard]] constexpr Dual<TValue> operator+(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;
template<class TValue>
[[nodiscard]] constexpr Dual<TValue> operator-(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;
template<class TValue>
[[nodiscard]] constexpr Dual<TValue> operator*(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;
// 商の微分 (a/b)' = (a'b - ab')/b² です。b の値が0なら非有限値になります。
template<class TValue>
[[nodiscard]] constexpr Dual<TValue> operator/(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;

template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator+(const Dual<TValue>& a, TScalar b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator+(TScalar a, const Dual<TValue>& b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator-(const Dual<TValue>& a, TScalar b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator-(TScalar a, const Dual<TValue>& b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator*(const Dual<TValue>& a, TScalar b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator*(TScalar a, const Dual<TValue>& b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator/(const Dual<TValue>& a, TScalar b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr Dual<TValue> operator/(TScalar a, const Dual<TValue>& b) noexcept;

// 比較は最内側の関数値だけで行います（微分係数は比較しません）。
template<class TValue>
[[nodiscard]] constexpr bool operator==(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr bool operator==(const Dual<TValue>& a, TScalar b) noexcept;
template<class TValue>
[[nodiscard]] constexpr std::partial_ordering operator<=>(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;
template<class TValue, Scalar TScalar>
[[nodiscard]] constexpr std::partial_ordering operator<=>(const Dual<TValue>& a, TScalar b) noexcept;

// 初等関数の連鎖律です。定義域外の振る舞い（NaN・±∞）は対応する浮動小数点関数に従います。
template<class TValue>
[[nodiscard]] Dual<TValue> Sin(const Dual<TValue>& a) noexcept;
template<class TValue>
[[nodiscard]] Dual<TValue> Cos(const Dual<TValue>& a) noexcept;
template<class TValue>
[[nodiscard]] Dual<TValue> Tan(const Dual<TValue>& a) noexcept;
template<class TValue>
[[nodiscard]] Dual<TValue> Exp(const Dual<TValue>& a) noexcept;
// x <= 0 では値・微分とも浮動小数点の Log と同じく NaN または -∞ になります。
template<class TValue>
[[nodiscard]] Dual<TValue> Log(const Dual<TValue>& a) noexcept;
// x = 0 は微分不可能点で、微分係数は +∞（シードが0なら NaN）になります。
template<class TValue>
[[nodiscard]] Dual<TValue> Sqrt(const Dual<TValue>& a) noexcept;
// 定数指数のべき乗 x^p です。微分係数は p·x^(p-1)·x' です。
template<class TValue, Scalar TScalar>
[[nodiscard]] Dual<TValue> Pow(const Dual<TValue>& a, TScalar exponent) noexcept;
// 変数指数のべき乗 a^b = exp(b·log a) です。a > 0 を前提とします。
template<class TValue>
[[nodiscard]] Dual<TValue> Pow(const Dual<TValue>& a, const Dual<TValue>& b) noexcept;
// 絶対値です。x = 0 は微分不可能点で、劣勾配の1つとして微分係数0を返す契約とします。
template<class TValue>
[[nodiscard]] Dual<TValue> Abs(const Dual<TValue>& a) noexcept;
}
#include "Raven/Math/AutomaticDifferentiation/Dual.inl"
