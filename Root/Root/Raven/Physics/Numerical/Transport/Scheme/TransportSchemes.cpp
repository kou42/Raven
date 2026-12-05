#include "Raven/Physics/Numerical/Transport/Scheme/TransportSchemes.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph::numerical
{

UpwindWeights ComputeUpwindWeights(double signedFlow, double diffusion)
{
    return { diffusion + std::max(0.0, signedFlow), diffusion + std::max(0.0, -signedFlow) };
}

void AccumulateConservativeFlux(UpwindWeights weights, double cellValue, double neighborValue,
    double& cellChange, double& neighborChange)
{
    const double transfer = weights.m_FromCell * cellValue - weights.m_FromNeighbor * neighborValue;
    cellChange -= transfer;
    neighborChange += transfer;
}

std::optional<GridPosition> TraceSemiLagrangianDeparture(GridPosition position, const GridPosition& velocity,
    const GridPosition& spacing, double dt)
{
    for (std::size_t axis = 0; axis < position.size(); ++axis)
    {
        position[axis] -= dt * velocity[axis] / spacing[axis];
        if (std::isfinite(position[axis]) == false)
        {
            return std::nullopt;
        }
    }
    return position;
}

} // namespace Raven::ph::numerical
