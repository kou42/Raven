#pragma once
#include <concepts>
#include <span>
namespace Raven::math
{
// 補償付き算術（compensated arithmetic）です。誤差なし変換（TwoSum / TwoProduct）で各演算の丸め誤差を別に集めて最後に足し戻し、
// 作業精度の約2倍の精度で計算したのと同等の結果を得ます。総和の補償は既存の KahanSum / NeumaierSum（MathNumeric.h）を使ってください。
// -ffast-math / /fp:fast では演算の並べ替えにより補償が消えるため効果がありません。

// 内積 Σ a_i·b_i を Ogita, Rump, Oishi, "Accurate Sum and Dot Product", SIAM J. Sci. Comput. 26(6), 2005 の Dot2 で計算します。
// 誤差の上限は |結果 - 厳密値| <= u·|厳密値| + γ_n²·Σ|a_i·b_i|（γ_n = n·u / (1 - n·u)）です。長さが異なる場合は短い方に合わせます。
template<std::floating_point T>
[[nodiscard]] T CompensatedDot(std::span<const T> a, std::span<const T> b) noexcept;

// 多項式（昇冪順の係数）を Graillat, Langlois, Louvet, "Compensated Horner Scheme", 2005 の CompHorner で評価します。
// Horner 法の各段の積と和の丸め誤差を、同じ Horner 法で評価した補正多項式として加えます。
// 誤差の上限は |結果 - p(x)| <= u·|p(x)| + γ_{2n}²·Σ|c_i|·|x|^i です（条件数の大きい根の近くでも Horner より桁落ちが少ない）。
template<std::floating_point T>
[[nodiscard]] T CompensatedHorner(std::span<const T> coefficients, T x) noexcept;
}
#include "Raven/Math/Precision/Compensated.inl"
