#pragma once

#include <cstddef>

namespace Raven::ph::numerical
{

enum class LinearMethod { Jacobi, ConjugateGradient, JacobiPreconditionedCG };
enum class LinearStatus { Converged, IterationLimit, InvalidInput, RequiresPositiveDefinite, Breakdown };

struct LinearSolveOptions
{
    std::size_t m_MaxIterations = 1000;
    double m_RelativeTolerance = 1e-8;
    double m_AbsoluteTolerance = 0.0;
};

struct LinearSolveResult
{
    LinearStatus m_Status = LinearStatus::InvalidInput;
    std::size_t m_Iterations = 0;
    double m_ResidualNorm = 0.0;
};

} // namespace Raven::ph::numerical
