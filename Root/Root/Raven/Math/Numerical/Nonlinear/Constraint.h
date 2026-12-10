#pragma once
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
namespace Raven::math
{
// 等式拘束 c(x)=0（c: ℝᴺ → ℝᴹ）を扱う汎用の拘束ソルバーです。
// 符号規約: Lagrangian は L(x,λ) = f(x) + λᵀc(x) とし、KKT 条件は ∇f + Jᵀλ = 0、c(x) = 0 です。
// PBD / XPBD / Joint などの物理固有の拘束（質量重み・コンプライアンス・Sub-step）は Physics 側の責務で、ここには含めません。

// 拘束射影の結果です。m_ConstraintViolation は ‖c(m_Value)‖₂ です。
template<std::floating_point T, std::size_t N>
struct ConstraintProjectionResult
{
    DenseVector<T, N> m_Value{};
    T m_ConstraintViolation = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// 点 x を拘束多様体 c(x)=0 へ射影します（Gauss-Newton 型の最小ノルム補正）。
// 各反復で Δx = -Jᵀ(J·Jᵀ)⁻¹c を適用します。これは線形化した拘束を満たす最小の移動量で、M <= N を前提とします。
// constraint は DenseVector<T,M> を、constraintJacobian は DenseMatrixRect<T,M,N> を返す callable です。
// ‖c‖₂ <= tolerance で収束、J·Jᵀ が特異（拘束が線形従属・Jacobian のランク落ち）なら SingularMatrix です。
template<std::size_t M, class C, class JC, std::floating_point T, std::size_t N>
requires (M >= 1 && M <= N)
[[nodiscard]] ConstraintProjectionResult<T, N> ProjectOntoConstraints(C&& constraint, JC&& constraintJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 32);

// KKT 系 [H Aᵀ; A 0] の解です。m_Solution は x、m_Multipliers は λ です。
template<std::floating_point T, std::size_t N, std::size_t M>
struct KKTSolution
{
    DenseVector<T, N> m_Solution{};
    DenseVector<T, M> m_Multipliers{};
};

// KKT 行列 [H Aᵀ; A 0]（(N+M)×(N+M)）を組み立てます。
template<std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] DenseMatrix<T, N + M> BuildKKTMatrix(const DenseMatrix<T, N>& hessian, const DenseMatrixRect<T, M, N>& constraintMatrix);

// KKT 系 [H Aᵀ; A 0]·[x; λ] = [-g; b] を解きます。
// 等式拘束付き二次計画 min ½xᵀHx + gᵀx s.t. Ax = b の停留点（H が拘束の零空間上で正定値なら最小点）を与えます。
// KKT 行列は不定値のため、Cholesky ではなく部分ピボット付き LU で解きます。特異な場合は nullopt です。
template<std::floating_point T, std::size_t N, std::size_t M>
[[nodiscard]] std::optional<KKTSolution<T, N, M>> SolveKKTSystem(const DenseMatrix<T, N>& hessian, const DenseVector<T, N>& gradient, const DenseMatrixRect<T, M, N>& constraintMatrix, const DenseVector<T, M>& constraintValue);

// Lagrange 乗数法（Newton-Lagrange 法）の結果です。
template<std::floating_point T, std::size_t N, std::size_t M>
struct LagrangeMultiplierResult
{
    DenseVector<T, N> m_Value{};
    DenseVector<T, M> m_Multipliers{};
    // ‖∇f + Jᵀλ‖₂ です。
    T m_StationarityNorm = std::numeric_limits<T>::infinity();
    // ‖c(x)‖₂ です。
    T m_ConstraintViolation = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// 等式拘束付き最適化 min f(x) s.t. c(x)=0 の KKT 条件を Newton 法（Newton-Lagrange 法）で解きます。
// 各反復で [W Jᵀ; J 0]·[Δx; λ⁺] = [-∇f; -c] を解き、x ← x + Δx、λ ← λ⁺ とします（直線探索なしの局所法）。
// gradient は ∇f（DenseVector<T,N>）、lagrangianHessian は (x, λ) を受け取り W = ∇²f + Σλ_i∇²c_i（DenseMatrix<T,N>）を返します。
// 拘束の曲率 Σλ_i∇²c_i を含めることで解の近傍で二次収束します。省略すると線形拘束以外では収束が遅くなり、
// 目的関数が線形の場合は KKT 行列が特異になるため、非線形拘束では必ず含めてください。
// 乗数の初期値は最小二乗推定 λ₀ = -(J·Jᵀ)⁻¹·J·∇f(x₀) です。
// 停留条件と拘束違反の両方が tolerance 以下で収束です。KKT 行列が特異なら SingularMatrix です。
template<std::size_t M, class G, class H, class C, class JC, std::floating_point T, std::size_t N>
requires (M >= 1 && M <= N)
[[nodiscard]] LagrangeMultiplierResult<T, N, M> SolveLagrangeMultiplier(G&& gradient, H&& lagrangianHessian, C&& constraint, JC&& constraintJacobian, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 64);
}
#include "Raven/Math/Numerical/Nonlinear/Constraint.inl"
