#pragma once
#include "Raven/Math/Numerical/IterativeStatus.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Calculus/Jacobian.h"
namespace Raven::math
{
// 連立非線形方程式 F(x)=0（F: ℝᴺ → ℝᴺ）の求解結果です。
// m_Status が Converged 以外でも m_Value には最後の反復値を格納します。
template<std::floating_point T, std::size_t N>
struct NonlinearSolveResult
{
    DenseVector<T, N> m_Value{};
    // 最後に評価した ‖F(m_Value)‖₂ です。
    T m_ResidualNorm = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    // F の評価回数です（数値 Jacobian のための評価も含みます）。
    std::size_t m_Evaluations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// 解析 Jacobian を使う減衰付き Newton 法で F(x)=0 を解きます。
// f は DenseVector<T,N> を受け取り DenseVector<T,N> を返し、jacobian は DenseMatrix<T,N>（J[i][j]=∂F_i/∂x_j）を返す callable とします。
// 各反復で J·Δx = -F を部分ピボット付き LU で解き、‖F‖₂ が減少するまで刻みを半分にする後退直線探索を行います。
// 減少する刻みが見つからない場合でも、最小刻みの点を受理して反復を続けます（局所的な停滞は最大反復数で打ち切ります）。
// ‖F‖₂ <= tolerance で収束です。LU のピボットが0（特異 Jacobian）なら SingularMatrix を返します。
template<class F, class J, std::floating_point T, std::size_t N>
[[nodiscard]] NonlinearSolveResult<T, N> NewtonSystemSolve(F&& f, J&& jacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 64);

// Jacobian を中心差分（Calculus/Jacobian）で近似する Jacobian-based Newton 法です。
// jacobianStep は数値微分の刻み幅で、全成分共通の絶対値です。1反復あたり F を 2N 回余分に評価します。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] NonlinearSolveResult<T, N> NewtonSystemSolveNumerical(F&& f, const DenseVector<T, N>& x, T jacobianStep, T tolerance, std::size_t limit = 64);
}
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.inl"
