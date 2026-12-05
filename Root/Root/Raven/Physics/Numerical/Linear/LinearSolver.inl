#include "Raven/Physics/Numerical/Linear/LinearPreconditioner.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>

namespace Raven::ph::numerical
{

template <LinearMethod Method, LinearOperatorLike TOperator>
LinearSolveResult SolveStatic(const TOperator& op, std::span<const double> rhs, std::span<double> solution,
    const LinearSolveOptions& options, LinearWorkspace& workspace)
{
    return SolveStatic<Method>(op, rhs, solution, options, workspace, {});
}

template <LinearMethod Method, LinearOperatorLike TOperator>
LinearSolveResult SolveStatic(const TOperator& op, std::span<const double> rhs, std::span<double> solution,
    const LinearSolveOptions& options, LinearWorkspace& workspace, const CpuExecution& execution)
{
    const auto count = op.GetSize();
    const std::less<const double*> before;
    if (count == 0 || rhs.size() != count || solution.size() != count ||
        (before(rhs.data(), solution.data() + count) && before(solution.data(), rhs.data() + count)) ||
        std::isfinite(options.m_AbsoluteTolerance) == false || options.m_AbsoluteTolerance < 0.0 ||
        std::isfinite(options.m_RelativeTolerance) == false || options.m_RelativeTolerance < 0.0 ||
        options.m_RelativeTolerance >= 1.0 || std::isfinite(LinearNorm(solution)) == false)
    {
        return {};
    }
    const double rhsNorm = LinearNorm(rhs);
    if (std::isfinite(rhsNorm) == false)
    {
        return {};
    }

    constexpr bool isJacobi = Method == LinearMethod::Jacobi;
    constexpr bool hasPreconditioner = Method == LinearMethod::JacobiPreconditionedCG;
    static_assert(isJacobi || hasPreconditioner || Method == LinearMethod::ConjugateGradient);
    const double unavailable = std::numeric_limits<double>::quiet_NaN();
    if constexpr (isJacobi == false)
    {
        if (op.IsSymmetricPositiveDefinite() == false)
        {
            return { LinearStatus::RequiresPositiveDefinite, 0, unavailable };
        }
    }

    auto& [residual, direction, applied, diagonal, candidate] = workspace.m_Buffers;
    for (auto& buffer : workspace.m_Buffers)
    {
        buffer.resize(count);
    }
    if constexpr (isJacobi || hasPreconditioner)
    {
        if (op.GetDiagonal(diagonal) == false || std::any_of(diagonal.begin(), diagonal.end(),
            [](double value)
            {
                return std::isfinite(value) == false || value == 0.0 || (hasPreconditioner && value < 0.0);
            }))
        {
            return { LinearStatus::Breakdown, 0, unavailable };
        }
    }

    const auto updateResidual = [&](std::span<const double> iterate)
    {
        if (op.Apply(iterate, applied) == false)
        {
            return unavailable;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            residual[i] = rhs[i] - applied[i];
        }
        return LinearNorm(residual);
    };
    const double threshold = std::max(options.m_AbsoluteTolerance, options.m_RelativeTolerance * rhsNorm);
    double residualNorm = updateResidual(solution);
    if (std::isfinite(residualNorm) == false)
    {
        return { LinearStatus::Breakdown, 0, residualNorm };
    }

    const linear::JacobiPreconditioner preconditioner(diagonal);
    double previousProduct = 0.0;
    std::size_t iterations = 0;
    while (iterations < options.m_MaxIterations && residualNorm > threshold)
    {
        if constexpr (isJacobi)
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                candidate[i] = solution[i] + residual[i] / diagonal[i];
            }
        }
        else
        {
            // candidate は探索方向の更新前だけ前処理済み残差として借用する。
            double product = 0.0;
            for (std::size_t i = 0; i < count; ++i)
            {
                candidate[i] = hasPreconditioner ? preconditioner.Apply(i, residual[i]) : residual[i];
                product += residual[i] * candidate[i];
            }
            if (product <= 0.0 || std::isfinite(product) == false)
            {
                return { LinearStatus::Breakdown, iterations, residualNorm };
            }
            const double beta = iterations == 0 ? 0.0 : product / previousProduct;
            previousProduct = product;
            for (std::size_t i = 0; i < count; ++i)
            {
                direction[i] = iterations == 0 ? candidate[i] : candidate[i] + beta * direction[i];
            }
            if (op.Apply(direction, applied) == false)
            {
                return { LinearStatus::Breakdown, iterations, residualNorm };
            }
            const double curvature = execution.m_Mode == CpuExecutionMode::Serial ?
                std::inner_product(direction.begin(), direction.end(), applied.begin(), 0.0) :
                DotProduct(direction, applied, execution, workspace.m_Dot);
            if (curvature <= 0.0 || std::isfinite(curvature) == false)
            {
                return { LinearStatus::Breakdown, iterations, residualNorm };
            }
            const double alpha = product / curvature;
            for (std::size_t i = 0; i < count; ++i)
            {
                candidate[i] = solution[i] + alpha * direction[i];
            }
        }
        if (std::isfinite(LinearNorm(candidate)) == false)
        {
            return { LinearStatus::Breakdown, iterations, residualNorm };
        }
        // 実残差を使って停止を判定し、失敗した反復の更新は呼び出し元へ公開しない。
        const double nextNorm = updateResidual(candidate);
        if (std::isfinite(nextNorm) == false)
        {
            return { LinearStatus::Breakdown, iterations, residualNorm };
        }
        std::copy(candidate.begin(), candidate.end(), solution.begin());
        residualNorm = nextNorm;
        ++iterations;
    }
    const auto status = residualNorm <= threshold ? LinearStatus::Converged : LinearStatus::IterationLimit;
    return { status, iterations, residualNorm };
}

} // namespace Raven::ph::numerical
