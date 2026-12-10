#pragma once
#include "Raven/Math/Calculus/Differentiation.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 多変数関数の数値偏微分・勾配です。
// スカラー場 f は DenseVector<T,N> を受け取って T を返す callable とします。
// 刻み幅 h は全成分で共通の絶対値です。成分ごとにスケールが大きく異なる場合は、呼び出し側で変数を正規化してください。
// 無効な刻み幅（0以下・非有限・点の ulp 未満）や範囲外の成分番号は NaN を返します。

// 成分 index に関する偏微分 ∂f/∂x_index を中心差分 O(h²) で求めます。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] T PartialDerivative(F&& f, const DenseVector<T, N>& x, std::size_t index, T h);

// 混合偏微分 ∂²f/∂x_i∂x_j を中心差分 O(h²) で求めます。
// i≠j は4点公式 (f(+,+) - f(+,-) - f(-,+) + f(-,-)) / 4h²、i=j は2階中心差分です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] T MixedPartialDerivative(F&& f, const DenseVector<T, N>& x, std::size_t i, std::size_t j, T h);

// N 次元の勾配 ∇f を成分ごとの中心差分で求めます。f の評価回数は 2N 回です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseVector<T, N> GradientND(F&& f, const DenseVector<T, N>& x, T h);

// 2変数関数 f(x,y) の勾配です。
template<class F, std::floating_point T>
[[nodiscard]] DenseVector<T, 2> Gradient2D(F&& f, T x, T y, T h);

// 3変数関数 f(x,y,z) の勾配です。
template<class F, std::floating_point T>
[[nodiscard]] DenseVector<T, 3> Gradient3D(F&& f, T x, T y, T z, T h);

// 方向微分 D_u f = ∇f·u を、正規化した方向 u に沿った中心差分で直接求めます（f の評価は2回）。
// direction は内部で単位ベクトルに正規化します。ゼロベクトル・非有限成分は NaN です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] T DirectionalDerivative(F&& f, const DenseVector<T, N>& x, const DenseVector<T, N>& direction, T h);
}
#include "Raven/Math/Calculus/Gradient.inl"
