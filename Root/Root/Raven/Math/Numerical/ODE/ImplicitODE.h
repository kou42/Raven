#pragma once
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
namespace Raven::math
{
// 一階常微分方程式 y' = f(t, y) の陰解法です。f の形は ExplicitODE と同じです。
// 各ステップで非線形方程式 G(z) = 0 を Phase 28 の Newton 法（NewtonSystemSolve）で解きます。
// 初期推定値は現在の状態 y です（硬い方程式では陽的予測子が大きく外れるため使いません）。
// 収束判定は ‖G(z)‖₂ <= tolerance（絶対値）です。Newton 法が収束しない場合、m_Status に理由を返し、m_Value は最後の反復値です。
// 陰解法は硬い方程式でも大きな刻みで安定ですが、精度は刻みに依存します（安定 ≠ 正確）。

// 陰解法の1ステップの結果です。
template<std::floating_point T, std::size_t N>
struct ImplicitStepResult
{
    DenseVector<T, N> m_Value{};
    std::size_t m_Iterations = 0;
    // f の評価回数です（数値 Jacobian のための評価も含みます）。
    std::size_t m_Evaluations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// 陰的 Euler 法（後退 Euler 法、1次、A安定かつL安定）です。z = y + h·f(t+h, z) を解きます。
// jacobian は (T t, const DenseVector<T,N>& y) を受け取り ∂f/∂y（DenseMatrix<T,N>）を返す callable です。
template<class F, class J, std::floating_point T, std::size_t N>
[[nodiscard]] ImplicitStepResult<T, N> ImplicitEulerStep(F&& f, J&& jacobian, T t, const DenseVector<T, N>& y, T h, T tolerance, std::size_t limit = 32);

// ∂f/∂y を中心差分で近似する陰的 Euler 法です。jacobianStep は数値微分の刻み幅です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] ImplicitStepResult<T, N> ImplicitEulerStepNumerical(F&& f, T t, const DenseVector<T, N>& y, T h, T jacobianStep, T tolerance, std::size_t limit = 32);

// 陰的中点法（2次、A安定、シンプレクティック）です。z = y + h·f(t+h/2, (y+z)/2) を解きます。
// 二次の保存量（調和振動子のエネルギー、角運動量など）を丸め誤差と Newton 法の許容誤差の範囲で厳密に保存します。
template<class F, class J, std::floating_point T, std::size_t N>
[[nodiscard]] ImplicitStepResult<T, N> ImplicitMidpointStep(F&& f, J&& jacobian, T t, const DenseVector<T, N>& y, T h, T tolerance, std::size_t limit = 32);

// ∂f/∂y を中心差分で近似する陰的中点法です。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] ImplicitStepResult<T, N> ImplicitMidpointStepNumerical(F&& f, T t, const DenseVector<T, N>& y, T h, T jacobianStep, T tolerance, std::size_t limit = 32);
}
#include "Raven/Math/Numerical/ODE/ImplicitODE.inl"
