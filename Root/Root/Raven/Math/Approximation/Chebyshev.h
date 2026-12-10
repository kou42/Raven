#pragma once
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>
namespace Raven::math
{
// 区間 [m_Lower, m_Upper] 上の Chebyshev 級数 f(x) ≈ Σ c_k·T_k(t) です。t = (2x - (lower + upper)) / (upper - lower) ∈ [-1, 1]。
// c_0 も他の項と同じ重みで足します（c_0/2 とする流儀ではありません）。区間外の x でも多項式として評価できますが、近似精度は保証しません。
template<std::floating_point T>
struct ChebyshevSeries
{
    std::vector<T> m_Coefficients;
    T m_Lower = -1;
    T m_Upper = 1;
};

// 第1種 Chebyshev 点 x_j（degree + 1 点）で f を補間する Chebyshev 級数を作ります。
// 補間点を区間端に集めるため、等間隔補間で起きる Runge 現象を避けられ、最良近似（Minimax）に近い誤差になります。
// lower < upper の有限区間でない場合は nullopt です。f は区間内で degree + 1 回だけ呼ばれます。
template<std::floating_point T, class F>
[[nodiscard]] std::optional<ChebyshevSeries<T>> FitChebyshev(F&& f, T lower, T upper, std::size_t degree);

// 正規化変数 t ∈ [-1, 1] で Σ c_k·T_k(t) を Clenshaw の漸化式で評価します。
// T_k を個別に計算せずに後ろ向きの3項漸化式で評価するため、単項式へ変換してから評価するより丸め誤差に強い方法です。
template<std::floating_point T>
[[nodiscard]] T EvaluateChebyshev(std::span<const T> coefficients, T t) noexcept;

// 元の変数 x で級数を評価します。区間が退化している（lower == upper）場合は c_0 を返します。
template<std::floating_point T>
[[nodiscard]] T EvaluateChebyshev(const ChebyshevSeries<T>& series, T x) noexcept;

// Chebyshev 級数を x の昇冪順の単項式係数へ変換します（EvaluatePolynomial で評価できる形）。
// 高次・区間が原点から遠い場合は係数が大きく打ち消し合い、桁落ちが増えます。評価精度が重要な場面では EvaluateChebyshev を使ってください。
template<std::floating_point T>
[[nodiscard]] std::vector<T> ChebyshevToMonomial(const ChebyshevSeries<T>& series);
}
#include "Raven/Math/Approximation/Chebyshev.inl"
