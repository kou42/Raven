#pragma once
namespace Raven::math
{
namespace detail
{
template<std::floating_point T, std::size_t N>
ImplicitStepResult<T, N> ToImplicitStepResult(const NonlinearSolveResult<T, N>& solve)
{
    ImplicitStepResult<T, N> result;
    result.m_Value = solve.m_Value;
    result.m_Iterations = solve.m_Iterations;
    result.m_Evaluations = solve.m_Evaluations;
    result.m_Status = solve.m_Status;
    return result;
}

// 陰的 Euler 法の残差 G(z) = z - y - h·f(t+h, z) です。
template<class F, std::floating_point T, std::size_t N>
auto ImplicitEulerResidual(F& f, T t, const DenseVector<T, N>& y, T h)
{
    return [&f, t, &y, h](const DenseVector<T, N>& z)
    {
        const DenseVector<T, N> slope = f(t + h, z);
        DenseVector<T, N> residual{};
        for (std::size_t i = 0; i < N; ++i)
        {
            residual[i] = z[i] - y[i] - h * slope[i];
        }
        return residual;
    };
}

// 陰的中点法の残差 G(z) = z - y - h·f(t+h/2, (y+z)/2) です。
template<class F, std::floating_point T, std::size_t N>
auto ImplicitMidpointResidual(F& f, T t, const DenseVector<T, N>& y, T h)
{
    return [&f, t, &y, h](const DenseVector<T, N>& z)
    {
        DenseVector<T, N> middle{};
        for (std::size_t i = 0; i < N; ++i)
        {
            middle[i] = T(0.5) * (y[i] + z[i]);
        }
        const DenseVector<T, N> slope = f(t + T(0.5) * h, middle);
        DenseVector<T, N> residual{};
        for (std::size_t i = 0; i < N; ++i)
        {
            residual[i] = z[i] - y[i] - h * slope[i];
        }
        return residual;
    };
}

// G'(z) = I - scale·h·∂f/∂y(time, point) です。陰的 Euler は scale=1、陰的中点は scale=1/2（中点の連鎖律）です。
template<std::floating_point T, std::size_t N>
DenseMatrix<T, N> ImplicitResidualJacobian(const DenseMatrix<T, N>& fJacobian, T h, T scale)
{
    DenseMatrix<T, N> result{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            result[i][j] = ((i == j) ? T(1) : T(0)) - scale * h * fJacobian[i][j];
        }
    }
    return result;
}
}

template<class F, class J, std::floating_point T, std::size_t N>
ImplicitStepResult<T, N> ImplicitEulerStep(F&& f, J&& jacobian, T t, const DenseVector<T, N>& y, T h, T tolerance, std::size_t limit)
{
    auto residual = detail::ImplicitEulerResidual(f, t, y, h);
    auto residualJacobian = [&jacobian, t, h](const DenseVector<T, N>& z)
    {
        return detail::ImplicitResidualJacobian(DenseMatrix<T, N>(jacobian(t + h, z)), h, T(1));
    };
    return detail::ToImplicitStepResult(NewtonSystemSolve(residual, residualJacobian, y, tolerance, limit));
}

template<class F, std::floating_point T, std::size_t N>
ImplicitStepResult<T, N> ImplicitEulerStepNumerical(F&& f, T t, const DenseVector<T, N>& y, T h, T jacobianStep, T tolerance, std::size_t limit)
{
    auto residual = detail::ImplicitEulerResidual(f, t, y, h);
    return detail::ToImplicitStepResult(NewtonSystemSolveNumerical(residual, y, jacobianStep, tolerance, limit));
}

template<class F, class J, std::floating_point T, std::size_t N>
ImplicitStepResult<T, N> ImplicitMidpointStep(F&& f, J&& jacobian, T t, const DenseVector<T, N>& y, T h, T tolerance, std::size_t limit)
{
    auto residual = detail::ImplicitMidpointResidual(f, t, y, h);
    auto residualJacobian = [&jacobian, t, &y, h](const DenseVector<T, N>& z)
    {
        DenseVector<T, N> middle{};
        for (std::size_t i = 0; i < N; ++i)
        {
            middle[i] = T(0.5) * (y[i] + z[i]);
        }
        return detail::ImplicitResidualJacobian(DenseMatrix<T, N>(jacobian(t + T(0.5) * h, middle)), h, T(0.5));
    };
    return detail::ToImplicitStepResult(NewtonSystemSolve(residual, residualJacobian, y, tolerance, limit));
}

template<class F, std::floating_point T, std::size_t N>
ImplicitStepResult<T, N> ImplicitMidpointStepNumerical(F&& f, T t, const DenseVector<T, N>& y, T h, T jacobianStep, T tolerance, std::size_t limit)
{
    auto residual = detail::ImplicitMidpointResidual(f, t, y, h);
    return detail::ToImplicitStepResult(NewtonSystemSolveNumerical(residual, y, jacobianStep, tolerance, limit));
}
}
