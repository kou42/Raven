#pragma once
#include "Raven/Math/Precision/DoubleWord.h"
namespace Raven::math
{
// 三角関数の引数還元の結果です。x = k·π/2 + r（|r| <= π/4 程度）として、m_Quadrant = k mod 4（0..3）と r を double-word で返します。
// sin(x) = (sin r, cos r, -sin r, -cos r)[m_Quadrant] のように象限から関数を選びます。
struct ReducedArgument
{
    int m_Quadrant = 0;
    DoubleDouble m_Remainder{};
};

// Cody–Waite 法で還元できる |x| の上限 2^20·π/2 です（π/2 の上位部分 33 ビットと k の積が厳密に表せる範囲）。
inline constexpr double CodyWaiteReductionMaxInput = 1647099.3291652855;

// Cody–Waite 法: π/2 を3つの double（fdlibm の pio2_1, pio2_2, pio2_2t、合計約 140 ビット）に分け、x - k·π/2 を順に引きます。
// |x| <= CodyWaiteReductionMaxInput の有限値で使います（範囲外・NaN・±∞ では m_Remainder が NaN になります）。
// 還元後の r の絶対誤差はおよそ |k|·2^-140 で、x が π/2 の倍数に極端に近い場合は r の相対誤差が大きくなります。
[[nodiscard]] ReducedArgument ReduceArgumentCodyWaite(double x) noexcept;

// Payne–Hanek 法: 2/π の 1408 ビットの表から、x の指数に応じて必要な 256 ビットだけを取り出し、整数演算で x·2/π mod 4 を計算します。
// すべての有限の double に対して、還元後の r を double-word の精度（相対誤差 約 2^-100 以下）で返します。NaN・±∞ は m_Remainder が NaN です。
// 演算は整数の加算・乗算だけなので、丸めモードや FMA の有無に依存しません（最後の π/2 倍だけ浮動小数点演算です）。
[[nodiscard]] ReducedArgument ReduceArgumentPayneHanek(double x) noexcept;

// |x| <= CodyWaiteReductionMaxInput なら Cody–Waite、それ以外は Payne–Hanek を使います。
[[nodiscard]] ReducedArgument ReduceArgument(double x) noexcept;
}
