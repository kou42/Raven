#pragma once
#include "Raven/Math/MathNumeric.h"
namespace Raven::math::fast
{
// 精度より速度を優先した近似関数です。通常の Raven::math::Sin 等（標準ライブラリと同じ精度・特殊値契約）とは名前空間で分け、
// 呼び出し側が「近似でよい」ことを明示して選ぶようにしています。T は float / double（IEEE 754）です。
//
// 共通の契約:
// - 多項式の係数は float の精度（相対誤差 2^-24 ≈ 6e-8）を目標に Remez 法（Raven::math::RemezPolynomial）で求めたものです。
//   T = double でも同じ係数を使うため、精度は float 相当で、double の標準関数の精度にはなりません。
// - 下記の誤差上限は MathStage8Tests で、double の標準関数を参照値として乱数入力（固定 Seed）で確認している値です。
//   すべての入力に対する証明済みの上限ではありません。
// - 丸めモードは既定の最近接偶数丸めを前提とします（整数への丸めに 1.5·2^(仮数ビット数) を足して引く手法を使うため）。
// - -ffast-math / /fp:fast では演算順序が変わり、Cody–Waite の引数還元が成り立たなくなるため、精度は保証しません。

// sin(x) の近似です。|x| <= FastTrigonometryMaxInput<T> で、最大絶対誤差の確認値は float: 1.5e-7、double: 3e-9 です。
// 範囲外・NaN・±∞ は std::sin にフォールバックします（引数還元の誤差が大きくなるため）。
template<UlpFloat T>
[[nodiscard]] T FastSin(T x) noexcept;

// cos(x) の近似です。範囲と誤差は FastSin と同じです。
template<UlpFloat T>
[[nodiscard]] T FastCos(T x) noexcept;

// sin と cos を同じ引数還元で同時に計算します。
template<UlpFloat T>
struct FastSinCosResult
{
    T m_Sin = 0;
    T m_Cos = 0;
};

template<UlpFloat T>
[[nodiscard]] FastSinCosResult<T> FastSinCos(T x) noexcept;

// tan(x) = sin(x) / cos(x) の近似です。極（cos(x) = 0）の近くでは相対誤差が大きくなります。
// 極から離れた |x| <= 1.4（極まで約 0.17）の範囲で最大相対誤差の確認値は float: 3e-7、double: 5e-9 です。
template<UlpFloat T>
[[nodiscard]] T FastTan(T x) noexcept;

// atan2(y, x) の近似です（戻り値の範囲 [-π, π]）。有限の入力で最大絶対誤差の確認値は float: 3.5e-7、double: 1.5e-8 です。
// (0, 0) と非有限の入力は std::atan2 にフォールバックし、符号付きゼロの規約も std::atan2 と同じです。
template<UlpFloat T>
[[nodiscard]] T FastAtan2(T y, T x) noexcept;

// exp(x) の近似です。最大相対誤差の確認値は float: 1.5e-7、double: 2.5e-9 です（結果が正規化数の範囲）。
// 結果がオーバーフローする x は +∞、0 にアンダーフローする x は 0、NaN は NaN を返します。結果が非正規化数の範囲では相対誤差が大きくなります。
template<UlpFloat T>
[[nodiscard]] T FastExp(T x) noexcept;

// log(x)（自然対数）の近似です。正の有限値で |誤差| / max(1, |log x|) の確認値は float: 1.5e-7、double: 2e-9 です（非正規化数の入力にも対応）。
// |log x| が大きいと結果自体の丸め（float で 60 付近の 1ulp ≈ 3.8e-6）が支配的になるため、この尺度で評価しています。
// x = 0 は -∞、負の値と NaN は NaN、+∞ は +∞ を返します。
template<UlpFloat T>
[[nodiscard]] T FastLog(T x) noexcept;

// 1/√x の近似です。ビット演算による初期値に Newton 反復 y ← y(3/2 - x·y²/2) を newtonIterations 回適用します。
// 正の正規化数の入力で、最大相対誤差の確認値は反復 1 回: 1.8e-3、2 回: 5e-6、3 回: float 2e-7 / double 5e-11 です。
// 0・負の値・非正規化数・±∞・NaN の結果は規定しません（ゲームでの正規化用途で、事前に長さ 0 を除外している前提）。
template<UlpFloat T>
[[nodiscard]] T FastInvSqrt(T x, int newtonIterations = 2) noexcept;

// 1/x の近似です。ビット演算による初期値に Newton 反復 y ← y(2 - x·y) を newtonIterations 回適用します。負の値にも対応します。
// |x| と 1/|x| がともに正規化数の範囲で、最大相対誤差の確認値は反復 1 回: 2.6e-3、2 回: 7e-6、3 回: float 2e-7 / double 5e-11 です。
// 0・±∞・NaN・非正規化数の結果は規定しません。
template<UlpFloat T>
[[nodiscard]] T FastReciprocal(T x, int newtonIterations = 2) noexcept;

// FastSin / FastCos / FastSinCos / FastTan で近似を使う入力範囲の上限 |x| です。
// Cody–Waite 法の π/2 の上位部分と還元後の整数 k の積が誤差なく表せる範囲に合わせています（float: |k| < 2^15、double: |k| < 2^20）。
template<UlpFloat T>
inline constexpr T FastTrigonometryMaxInput = std::same_as<T, float> ? T(8192) : T(1.0e5);
}
#include "Raven/Math/Approximation/FastMath.inl"
