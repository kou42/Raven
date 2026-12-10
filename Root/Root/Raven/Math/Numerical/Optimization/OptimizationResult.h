#pragma once
#include "Raven/Math/Numerical/IterativeStatus.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
namespace Raven::math
{
// 多変数最小化 min f(x)（f: ℝᴺ → ℝ）の結果です。
// m_Status が Converged 以外でも、m_Value にはそれまでに見つかった最良（最後に受理した）点を格納します。
template<std::floating_point T, std::size_t N>
struct OptimizationResult
{
    DenseVector<T, N> m_Value{};
    // f(m_Value) です。
    T m_Objective = std::numeric_limits<T>::infinity();
    // 停止判定に使った勾配の大きさです（ProjectedGradient は射影勾配、Nelder-Mead は勾配を使わないため NaN）。
    T m_GradientNorm = std::numeric_limits<T>::quiet_NaN();
    std::size_t m_Iterations = 0;
    std::size_t m_FunctionEvaluations = 0;
    std::size_t m_GradientEvaluations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};

// 1変数最小化の結果です。
template<std::floating_point T>
struct ScalarMinimumResult
{
    T m_Position = std::numeric_limits<T>::quiet_NaN();
    T m_Value = std::numeric_limits<T>::infinity();
    std::size_t m_Iterations = 0;
    std::size_t m_Evaluations = 0;
    IterativeStatus m_Status = IterativeStatus::MaxIterations;
};
}
