#pragma once
#include "Raven/Math/Approximation/Chebyshev.h"
#include <concepts>
#include <cstddef>
#include <optional>
namespace Raven::math
{
// 最良近似で最小化する誤差の種類です。
enum class MinimaxErrorKind
{
    // max |p(x) - f(x)| を最小化します。
    Absolute,
    // max |p(x) - f(x)| / |f(x)| を最小化します。区間内で f(x) = 0 になる関数には使えません（RemezPolynomial は nullopt を返します）。
    Relative,
};

template<std::floating_point T>
struct MinimaxOptions
{
    MinimaxErrorKind m_ErrorKind = MinimaxErrorKind::Absolute;
    std::size_t m_MaxIterations = 50;
    // 参照点での誤差の大きさの最大と最小の差が、最大値のこの割合以下になったら等振動に達したとみなして終了します。
    T m_Tolerance = T(1e-6);
    // 誤差関数の極値探索に使う格子の密度（参照点1個あたりの標本数）です。
    std::size_t m_SamplesPerNode = 64;
};

// Remez 法の結果です。多項式は区間 [lower, upper] 上の Chebyshev 級数で返します（単項式が必要なら ChebyshevToMonomial を使います）。
template<std::floating_point T>
struct MinimaxResult
{
    ChebyshevSeries<T> m_Series;
    // 最終反復の極値探索格子（と精密化した極値点）で測った最大誤差です（MinimaxErrorKind に従う絶対誤差または相対誤差）。
    T m_MaxError = 0;
    // 最後に解いた連立方程式の等振動誤差 |E| です。最良近似では m_MaxError と一致し、両者の差が収束度合いの目安になります。
    T m_LevelledError = 0;
    std::size_t m_Iterations = 0;
    bool m_IsConverged = false;
};

// Remez の交換法で、区間 [lower, upper] 上の degree 次の最良（Minimax）多項式近似を求めます。
// 1. degree + 2 個の参照点で p(x_i) + (-1)^i·E·s(x_i) = f(x_i)（s は絶対誤差で 1、相対誤差で |f(x_i)|）を解く
// 2. 誤差関数の符号が交代する各区間の極値を新しい参照点とする
// を等振動になるまで繰り返します。f は区間内で連続であることを前提とします（不連続や特異点があると収束しません）。
// 区間が不正、初回の連立方程式が特異、相対誤差で f(x) = 0 となる標本点がある場合は nullopt を返します。
// 2回目以降に degree + 2 個の交代する極値が見つからない（誤差が丸め誤差に埋もれた場合など）か方程式が特異になった場合は、
// 直前の反復の結果を m_IsConverged = false で返します。
template<std::floating_point T, class F>
[[nodiscard]] std::optional<MinimaxResult<T>> RemezPolynomial(F&& f, T lower, T upper, std::size_t degree, const MinimaxOptions<T>& options = {});
}
#include "Raven/Math/Approximation/Minimax.inl"
