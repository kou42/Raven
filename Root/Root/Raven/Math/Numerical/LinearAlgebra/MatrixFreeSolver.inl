#pragma once

#include <algorithm>
#include <functional>
#include <numeric>

namespace Raven::math
{
template<std::floating_point T>
std::optional<MatrixFreeJacobi<T>> MatrixFreeJacobi<T>::FromDiagonal(std::span<const T> diagonal)
{
    MatrixFreeJacobi preconditioner;
    preconditioner.m_InverseDiagonal.reserve(diagonal.size());
    for (const T value : diagonal)
    {
        if (std::isfinite(value) == false || value <= T{})
        {
            return std::nullopt;
        }
        const T inverse = T{1} / value;
        if (std::isfinite(inverse) == false)
        {
            return std::nullopt;
        }
        preconditioner.m_InverseDiagonal.push_back(inverse);
    }
    return preconditioner;
}

template<std::floating_point T>
bool MatrixFreeJacobi<T>::operator()(std::span<const T> input, std::span<T> output) const
{
    if (input.size() != m_InverseDiagonal.size() || output.size() != input.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        output[i] = input[i] * m_InverseDiagonal[i];
    }
    return true;
}

namespace detail
{
template<std::floating_point T>
bool MatrixFreeFinite(std::span<const T> values)
{
    return std::ranges::all_of(values, [](T value) { return std::isfinite(value); });
}

template<std::floating_point T>
T MatrixFreeNorm(std::span<const T> values)
{
    T norm{};
    for (T value : values)
    {
        norm = std::hypot(norm, value);
    }
    return norm;
}
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator>
MatrixFreeResult<T> SolveMatrixFreeCG(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const IterativeSolveOptions<T>& options)
{
    return SolveMatrixFreePCG(op, rhs, solution,
        [](std::span<const T> input, std::span<T> output)
        {
            std::ranges::copy(input, output.begin());
            return true;
        }, options);
}

template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
MatrixFreeResult<T> SolveMatrixFreePCG(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner, const IterativeSolveOptions<T>& options)
{
    MatrixFreeResult<T> result;
    const std::size_t size = op.GetSize();
    const std::less<const T*> isBefore;
    if (rhs.size() != size || solution.size() != size || detail::IsValidIterativeOptions(options) == false ||
        detail::MatrixFreeFinite(rhs) == false || detail::MatrixFreeFinite<T>(solution) == false ||
        (size > 0 && isBefore(rhs.data(), solution.data() + size) &&
            isBefore(solution.data(), rhs.data() + size)))
    {
        return result;
    }
    const T rhsNorm = detail::MatrixFreeNorm(rhs);
    if (std::isfinite(rhsNorm) == false)
    {
        return result;
    }
    const T scale = rhsNorm == T{} ? T{1} : rhsNorm;
    std::vector<T> residual(size);
    std::vector<T> conditioned(size);
    std::vector<T> direction(size);
    std::vector<T> product(size);
    const auto measureResidual = [&]()
    {
        if (op.Apply(solution, product) == false || detail::MatrixFreeFinite<T>(product) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            result.m_RelativeResidual = std::numeric_limits<T>::infinity();
            return false;
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            residual[i] = rhs[i] - product[i];
        }
        if (detail::MatrixFreeFinite<T>(residual) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            result.m_RelativeResidual = std::numeric_limits<T>::infinity();
            return false;
        }
        result.m_RelativeResidual = detail::MatrixFreeNorm<T>(residual) / scale;
        return true;
    };
    if (measureResidual() == false)
    {
        return result;
    }
    if (result.m_RelativeResidual <= options.m_Tolerance)
    {
        result.m_Status = MatrixFreeStatus::Converged;
        return result;
    }
    result.m_Status = MatrixFreeStatus::IterationLimit;
    T previousRho{};
    while (result.m_RelativeResidual > options.m_Tolerance && result.m_Iterations < options.m_MaxIterations)
    {
        if (preconditioner(residual, conditioned) == false || detail::MatrixFreeFinite<T>(conditioned) == false)
        {
            result.m_Status = MatrixFreeStatus::PreconditionerFailure;
            break;
        }
        const T rho = std::inner_product(residual.begin(), residual.end(), conditioned.begin(), T{});
        if (std::isfinite(rho) == false || rho <= T{})
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            break;
        }
        const T beta = previousRho == T{} ? T{} : rho / previousRho;
        for (std::size_t i = 0; i < size; ++i)
        {
            direction[i] = previousRho == T{} ? conditioned[i] : std::fma(beta, direction[i], conditioned[i]);
        }
        if (detail::MatrixFreeFinite<T>(direction) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            break;
        }
        if (op.Apply(direction, product) == false || detail::MatrixFreeFinite<T>(product) == false)
        {
            result.m_Status = MatrixFreeStatus::OperatorFailure;
            result.m_RelativeResidual = std::numeric_limits<T>::infinity();
            return result;
        }
        const T curvature = std::inner_product(direction.begin(), direction.end(), product.begin(), T{});
        if (std::isfinite(curvature) == false || curvature <= T{})
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            break;
        }
        const T alpha = rho / curvature;
        for (std::size_t i = 0; i < size; ++i)
        {
            conditioned[i] = std::fma(alpha, direction[i], solution[i]);
            residual[i] = std::fma(-alpha, product[i], residual[i]);
        }
        if (detail::MatrixFreeFinite<T>(conditioned) == false || detail::MatrixFreeFinite<T>(residual) == false)
        {
            result.m_Status = MatrixFreeStatus::Breakdown;
            break;
        }
        std::ranges::copy(conditioned, solution.begin());
        ++result.m_Iterations;
        previousRho = rho;
        if (detail::MatrixFreeNorm<T>(residual) / scale <= options.m_Tolerance)
        {
            // 漸化式の残差だけで収束としません。ずれが残る場合は真の残差で再始動します。
            if (measureResidual() == false)
            {
                return result;
            }
            if (result.m_RelativeResidual <= options.m_Tolerance)
            {
                result.m_Status = MatrixFreeStatus::Converged;
                return result;
            }
            previousRho = T{};
        }
    }
    if (measureResidual() == true && result.m_RelativeResidual <= options.m_Tolerance)
    {
        result.m_Status = MatrixFreeStatus::Converged;
    }
    return result;
}
}
