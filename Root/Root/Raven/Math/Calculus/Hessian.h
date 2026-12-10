#pragma once
#include "Raven/Math/Calculus/Gradient.h"
namespace Raven::math
{
// Hessian 行列 H[i][j] = ∂²f/∂x_i∂x_j を MixedPartialDerivative で求めます。
// 上三角（i <= j）だけを評価して下三角へ写すため、結果は丸め誤差を含めて厳密に対称です。
// f の評価回数は、対角 3N 回と非対角 4·N(N-1)/2 回の合計です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] DenseMatrix<T, N> Hessian(F&& f, const DenseVector<T, N>& x, T h);
}
#include "Raven/Math/Calculus/Hessian.inl"
