#pragma once
#include "Raven/Math/Numerical/Optimization/OptimizationResult.h"
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseQR.h"
namespace Raven::math
{
// 非線形最小二乗 min ½‖r(x)‖₂²（r: ℝᴺ → ℝᴹ）の結果です。
template<std::floating_point T, std::size_t N>
struct NonlinearLeastSquaresResult
{
    DenseVector<T, N> m_Value{};
    // ‖r(m_Value)‖₂ です。
    T m_ResidualNorm = std::numeric_limits<T>::infinity();
    // 目的関数の勾配 Jᵀr の最大絶対値成分（∞ノルム）です。
    T m_GradientNorm = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    // r の評価回数です（数値 Jacobian のための評価も含みます）。
    std::size_t m_Evaluations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// residual は DenseVector<T,N> を受け取り std::array<T,M> を、residualJacobian は DenseMatrixRect<T,M,N>（J[i][j]=∂r_i/∂x_j）を返します。
// M は residual の戻り値から推論します。停止条件は共通で、‖Jᵀr‖∞ <= tolerance、
// または更新量 ‖Δx‖₂ <= tolerance·(‖x‖₂ + tolerance) です。

// Gauss-Newton 法です（M >= N）。J·Δx ≈ -r を Householder QR の最小二乗で解き（正規方程式による条件数の二乗化を避けます）、
// ‖r‖ が減少するまで刻みを半分にします。J が列フルランクでない場合は SingularMatrix です。
// 残差が大きい問題や初期値が遠い場合は収束しないことがあり、その場合は LevenbergMarquardt を使ってください。
template<class R, class JR, std::floating_point T, std::size_t N>
requires (JacobianRowCount<R, T, N> >= N)
[[nodiscard]] NonlinearLeastSquaresResult<T, N> GaussNewton(R&& residual, JR&& residualJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 200);

// Levenberg-Marquardt 法です。(JᵀJ + μI)·Δx = -Jᵀr を Cholesky で解き、
// 実際の減少量と線形モデルの予測減少量の比 ρ で減衰係数 μ を調整します（Nielsen の更新則, Madsen-Nielsen-Tingleff 2004）。
// μ₀ = initialDamping·max(diag(JᵀJ)) です。μ > 0 のため J がランク落ちしていても解けます（M < N も可）。
// m_Iterations は棄却した試行も含む反復数です。
template<class R, class JR, std::floating_point T, std::size_t N>
[[nodiscard]] NonlinearLeastSquaresResult<T, N> LevenbergMarquardt(R&& residual, JR&& residualJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 500, T initialDamping = T(1e-3));
}
#include "Raven/Math/Numerical/Optimization/LeastSquaresOptimizer.inl"
