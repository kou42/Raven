#pragma once
#include "Raven/Math/Calculus/Gradient.h"
#include <tuple>
#include <type_traits>
namespace Raven::math
{
// ベクトル値関数 F: ℝᴺ → ℝᴹ の出力次元 M です。F は DenseVector<T,N> を受け取り std::array<T,M> を返す callable とします。
template<class F, std::floating_point T, std::size_t N>
inline constexpr std::size_t JacobianRowCount = std::tuple_size_v<std::remove_cvref_t<std::invoke_result_t<F&, const DenseVector<T, N>&>>>;

// Jacobian 行列 J[i][j] = ∂F_i/∂x_j を中心差分 O(h²) で求めます。
// 行が出力成分、列が入力成分です（M×N）。F の評価回数は 2N 回です。
// 無効な刻み幅の場合は全成分 NaN になります。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseMatrixRect<T, JacobianRowCount<F, T, N>, N> Jacobian(F&& f, const DenseVector<T, N>& x, T h);
}
#include "Raven/Math/Calculus/Jacobian.inl"
