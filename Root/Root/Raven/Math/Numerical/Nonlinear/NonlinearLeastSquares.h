#pragma once
#include "Raven/Math/Numerical/Optimization/LeastSquaresOptimizer.h"
namespace Raven::math
{
// 非線形最小二乗 min ½‖r(x)‖₂² を、数値 Jacobian（Calculus/Jacobian の中心差分）と Levenberg-Marquardt 法で解きます。
// 解析 Jacobian がある場合は LevenbergMarquardt / GaussNewton を直接使ってください。
// residual は DenseVector<T,N> を受け取り std::array<T,M> を返す callable です。jacobianStep は数値微分の刻み幅です。
// M = N かつ残差0の解があれば、連立非線形方程式 r(x)=0 を Newton 法より広い収束域で解く用途にも使えます。
template<class R, std::floating_point T, std::size_t N>
[[nodiscard]] NonlinearLeastSquaresResult<T, N> SolveNonlinearLeastSquares(R&& residual, const DenseVector<T, N>& x, T jacobianStep, T tolerance, std::size_t limit = 500);
}
#include "Raven/Math/Numerical/Nonlinear/NonlinearLeastSquares.inl"
