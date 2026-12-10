#pragma once
#include "Raven/Math/Deterministic/FixedPoint.h"
namespace Raven::math
{
// 固定小数点（FixedPoint）のラジアン角に対する決定論的な三角関数です。内部は整数の加算・乗算・シフトだけで計算するため、
// コンパイラ・最適化・CPU・丸めモード・FMA の有無によらず、同じ入力に同じビット列を返します。
// 決定論と精度は別の契約です。精度は MathStage8Tests で double の標準関数と比較し、次の最大絶対誤差以下であることを確認しています。
//   DeterministicSin / Cos: 内部は Q30（2^-30 ≈ 9.3e-10）の5次多項式です。Q16.16 では 8e-6（約 0.5 LSB）、Q32.32 では 3e-9（約 13 LSB）です。
//     角度から位相への変換は 2^-64 精度の 1/(2π) を使うため、|angle| が大きくても周期の誤差はほとんど増えません。
//   DeterministicAtan2: 40 段の CORDIC（ベクトルモード、角度は 1 周 = 2^40 の整数）です。Q16.16 では 8e-6、Q32.32 では 2e-10 です。
// FractionBits は 32 以下に対応します（内部 Q30 の値を FractionBits へ丸めて返すため、それより細かい精度にはなりません）。
template<std::signed_integral TStorage, int FractionBits>
struct FixedSinCosResult
{
    FixedPoint<TStorage, FractionBits> m_Sin;
    FixedPoint<TStorage, FractionBits> m_Cos;
};

template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedSinCosResult<TStorage, FractionBits> DeterministicSinCos(FixedPoint<TStorage, FractionBits> angle) noexcept;

template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> DeterministicSin(FixedPoint<TStorage, FractionBits> angle) noexcept;

template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> DeterministicCos(FixedPoint<TStorage, FractionBits> angle) noexcept;

// atan2(y, x) を (-π, π] で返します。(0, 0) は 0、y = 0 かつ x < 0 は +π です（固定小数点には -0 がないため常に +π）。
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> DeterministicAtan2(FixedPoint<TStorage, FractionBits> y, FixedPoint<TStorage, FractionBits> x) noexcept;
}
#include "Raven/Math/Deterministic/DeterministicTrigonometry.inl"
