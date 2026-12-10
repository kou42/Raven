#pragma once
#include "Raven/Math/Numerical/Optimization/OptimizationResult.h"
#include "Raven/Math/Numerical/Nonlinear/NewtonSystem.h"
namespace Raven::math
{
// 直線探索の結果です。m_Succeeded が false の場合、m_Step と m_Value は最後に試した刻みの値です。
template<std::floating_point T, std::size_t N>
struct LineSearchResult
{
    T m_Step = 0;
    // f(x + m_Step·d) です。
    T m_Value = std::numeric_limits<T>::quiet_NaN();
    // ∇f(x + m_Step·d) です。勾配を評価しない Armijo 探索では未設定（0）です。
    DenseVector<T, N> m_Gradient{};
    std::size_t m_FunctionEvaluations = 0;
    std::size_t m_GradientEvaluations = 0;
    bool m_Succeeded = false;
};

// Armijo 条件（十分減少条件）f(x+αd) <= f(x) + c₁·α·∇f(x)ᵀd を満たすまで α を shrink 倍に縮める後退直線探索です。
// value は f(x)、gradient は ∇f(x) です。d が降下方向でない（∇fᵀd >= 0）場合や引数が無効な場合は即座に失敗します。
// 0 < sufficientDecrease < 1、0 < shrink < 1 を要求します。
template<class F, std::floating_point T, std::size_t N>
[[nodiscard]] LineSearchResult<T, N> ArmijoLineSearch(F&& f, const DenseVector<T, N>& x, T value, const DenseVector<T, N>& gradient, const DenseVector<T, N>& direction, T initialStep = T(1), T sufficientDecrease = T(1e-4), T shrink = T(0.5), std::size_t limit = 60);

// 強 Wolfe 条件（Armijo 条件と |∇f(x+αd)ᵀd| <= c₂·|∇f(x)ᵀd|）を満たす刻みを探す直線探索です（Nocedal & Wright, Algorithm 3.5/3.6）。
// 区間を拡大して条件を満たす刻みを含む区間を見つけ、二分法で絞り込みます（zoom）。
// 曲率条件により sᵀy > 0 が保証されるため、BFGS / L-BFGS の逆 Hessian 近似を正定値に保てます。
// 0 < c₁ < c₂ < 1 を要求します。準 Newton 法では c₂ = 0.9 が標準です。
template<class F, class G, std::floating_point T, std::size_t N>
[[nodiscard]] LineSearchResult<T, N> WolfeLineSearch(F&& f, G&& gradientFunction, const DenseVector<T, N>& x, T value, const DenseVector<T, N>& gradient, const DenseVector<T, N>& direction, T initialStep = T(1), T sufficientDecrease = T(1e-4), T curvature = T(0.9), std::size_t limit = 60);
}
#include "Raven/Math/Numerical/Optimization/LineSearch.inl"
