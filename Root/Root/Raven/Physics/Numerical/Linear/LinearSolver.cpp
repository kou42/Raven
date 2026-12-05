#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

#include <algorithm>
#include <cmath>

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
    switch (method)
    {
    case LinearMethod::Jacobi:
        return SolveStatic<LinearMethod::Jacobi>(op, rhs, solution, options, workspace);
    case LinearMethod::ConjugateGradient:
        return SolveStatic<LinearMethod::ConjugateGradient>(op, rhs, solution, options, workspace);
    case LinearMethod::JacobiPreconditionedCG:
        return SolveStatic<LinearMethod::JacobiPreconditionedCG>(op, rhs, solution, options, workspace);
    }
    return {};
}

} // namespace Raven::ph::numerical
