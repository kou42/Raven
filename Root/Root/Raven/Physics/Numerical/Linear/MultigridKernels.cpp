#include "Raven/Physics/Numerical/Linear/MultigridKernels.h"

#include <algorithm>

namespace Raven::ph::numerical::multigrid
{

void RestrictResidual(std::span<const std::uint32_t> parent, std::span<const double> fine, std::span<double> coarse)
{
    std::fill(coarse.begin(), coarse.end(), 0.0);
    for (std::size_t i = 0; i < parent.size(); ++i)
    {
        coarse[parent[i]] += fine[i];
    }
}

void ProlongateCorrection(std::span<const std::uint32_t> parent, std::span<const double> coarse, std::span<double> fine)
{
    for (std::size_t i = 0; i < parent.size(); ++i)
    {
        fine[i] += coarse[parent[i]];
    }
}

} // namespace Raven::ph::numerical::multigrid
