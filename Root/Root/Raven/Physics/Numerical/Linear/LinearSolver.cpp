#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>

namespace Raven::ph::numerical
{
double LinearNorm(std::span<const double> values)
{
    double scale = 0.0;
    for (const double value : values)
    {
        if (std::isfinite(value) == false)
        {
            return std::abs(value);
        }
        scale = std::max(scale, std::abs(value));
    }
    if (scale == 0.0)
    {
        return 0.0;
    }
    double squares = 0.0;
    const double inverse = 1.0 / scale;
    if (std::isfinite(inverse))
    {
        // 正規化ループを連続アクセスの積和に保つ。極小値では逆数のあふれを避ける。
        for (const double value : values)
        {
            const double normalized = value * inverse;
            squares += normalized * normalized;
        }
    }
    else
    {
        for (const double value : values)
        {
            const double normalized = value / scale;
            squares += normalized * normalized;
        }
    }
    return scale * std::sqrt(squares);
}

LinearSolveResult Solve(const LinearOperator& op, LinearMethod method, std::span<const double> rhs,
    std::span<double> solution, const LinearSolveOptions& options, LinearWorkspace& workspace)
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

    const bool isJacobi = method == LinearMethod::Jacobi;
    const bool hasPreconditioner = method == LinearMethod::JacobiPreconditionedCG;
    if (isJacobi == false && hasPreconditioner == false && method != LinearMethod::ConjugateGradient)
    {
        return {};
    }
    const double unavailable = std::numeric_limits<double>::quiet_NaN();
    if (isJacobi == false && op.IsSymmetricPositiveDefinite() == false)
    {
        return { LinearStatus::RequiresPositiveDefinite, 0, unavailable };
    }

    auto& [residual, direction, applied, diagonal, candidate] = workspace.m_Buffers;
    for (auto& buffer : workspace.m_Buffers)
    {
        buffer.resize(count);
    }
    if (isJacobi || hasPreconditioner)
    {
        if (op.GetDiagonal(diagonal) == false || std::any_of(diagonal.begin(), diagonal.end(),
            [hasPreconditioner](double value)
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

    double previousProduct = 0.0;
    std::size_t iterations = 0;
    while (iterations < options.m_MaxIterations && residualNorm > threshold)
    {
        if (isJacobi)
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
                candidate[i] = hasPreconditioner ? residual[i] / diagonal[i] : residual[i];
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
            const double curvature = std::inner_product(direction.begin(), direction.end(), applied.begin(), 0.0);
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
