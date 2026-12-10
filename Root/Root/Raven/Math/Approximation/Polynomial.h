#pragma once
#include <concepts>
#include <cstddef>
#include <span>
#include <vector>
namespace Raven::math
{
// 多項式の係数は昇冪順です: coefficients[i] が x^i の係数で、p(x) = c0 + c1·x + c2·x² + ... を表します。
// 空の係数列は恒等的に 0 の多項式として扱います。

// Horner 法で p(x) を評価します。乗算と加算をそれぞれ次数回だけ行い、逐次的な評価として誤差が小さい方法です。
// 評価は直前の結果に依存する逐次計算のため、命令レベルの並列性は低くなります。
template<std::floating_point T>
[[nodiscard]] constexpr T EvaluatePolynomial(std::span<const T> coefficients, T x) noexcept;

// EvaluatePolynomial と同じ Horner 法です（名前でアルゴリズムを明示したい場合に使います）。
template<std::floating_point T>
[[nodiscard]] constexpr T EvaluateHorner(std::span<const T> coefficients, T x) noexcept;

// Estrin 法で p(x) を評価します。係数を2個ずつ (c0 + c1·x), (c2 + c3·x), ... とまとめ、x², x⁴, ... で木構造に結合します。
// 依存関係の深さが O(log n) になるため、スーパースカラー CPU で Horner より高速になり得ます。
// 演算の順序が Horner と異なるため、結果は Horner と丸め誤差の範囲で一致し、ビット単位では一致しない場合があります。
template<std::floating_point T>
[[nodiscard]] T EvaluateEstrin(std::span<const T> coefficients, T x) noexcept;

// p(x) とその導関数 p'(x) を Horner 法で同時に評価した結果です。
template<std::floating_point T>
struct PolynomialValueAndDerivative
{
    T m_Value = 0;
    T m_Derivative = 0;
};

template<std::floating_point T>
[[nodiscard]] constexpr PolynomialValueAndDerivative<T> EvaluatePolynomialWithDerivative(std::span<const T> coefficients, T x) noexcept;

// 点 center における導関数値 f(center), f'(center), f''(center), ... から Taylor 多項式の係数 c_k = f^(k)(center) / k! を作ります。
// 返す係数は (x - center) の昇冪順で、EvaluateTaylor で評価します。
template<std::floating_point T>
[[nodiscard]] std::vector<T> MakeTaylorCoefficients(std::span<const T> derivatives);

// (x - center) の昇冪順の係数で Taylor 多項式を評価します。
template<std::floating_point T>
[[nodiscard]] constexpr T EvaluateTaylor(std::span<const T> coefficients, T center, T x) noexcept;

namespace detail
{
// n×n の行優先の密行列 a と右辺 b について a·x = b を部分ピボット付き Gauss 消去で解き、解を b に書き込みます。
// 近似係数の計算（Padé・Remez）のように実行時に大きさが決まる小さな系に使います。ピボットの絶対値が 0 以下なら false です。
template<std::floating_point T>
bool SolveLinearSystemInPlace(std::vector<T>& a, std::vector<T>& b, std::size_t n);
}
}
#include "Raven/Math/Approximation/Polynomial.inl"
