#include "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h"

#include "Raven/Physics/Numerical/Transport/Scheme/TransportSchemes.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::ph::numerical
{

std::optional<ImplicitGridTransportOperator> ImplicitGridTransportOperator::Create(GridIndex extent, GridPosition spacing,
    double dt, GridPosition diffusion, std::span<const math::Vec3> positiveFaceVelocity)
{
    ImplicitGridTransportOperator op;
    std::size_t count = 1;
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (extent[axis] == 0 || count > std::numeric_limits<std::size_t>::max() / extent[axis] ||
            std::isfinite(spacing[axis]) == false || spacing[axis] <= 0.0 ||
            (extent[axis] > 1 && (std::isfinite(diffusion[axis]) == false || diffusion[axis] < 0.0)))
        {
            return std::nullopt;
        }
        op.m_Stride[axis] = count;
        count *= extent[axis];
    }
    if (std::isfinite(dt) == false || dt <= 0.0 || (positiveFaceVelocity.empty() == false && positiveFaceVelocity.size() != count) ||
        count > std::numeric_limits<std::size_t>::max() / 3)
    {
        return std::nullopt;
    }
    op.m_Extent = extent;
    op.m_Count = count;
    op.m_FromCell.assign(count * 3, 0.0);
    op.m_FromNeighbor.assign(count * 3, 0.0);
    op.m_Diagonal.assign(count, 1.0);
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            // 外周の正軸面は不透過なので重みを持ちません（陽的経路と同じ判定）。
            if ((cell / op.m_Stride[axis]) % extent[axis] + 1 == extent[axis])
            {
                continue;
            }
            const double speed = positiveFaceVelocity.empty() ? 0.0 : positiveFaceVelocity[cell][axis];
            const double flow = dt * speed / spacing[axis];
            if (std::isfinite(speed) == false || std::isfinite(flow) == false)
            {
                return std::nullopt;
            }
            const auto weights = ComputeUpwindWeights(flow, diffusion[axis]);
            op.m_FromCell[cell * 3 + axis] = weights.m_FromCell;
            op.m_FromNeighbor[cell * 3 + axis] = weights.m_FromNeighbor;
            op.m_Diagonal[cell] += weights.m_FromCell;
            op.m_Diagonal[cell + op.m_Stride[axis]] += weights.m_FromNeighbor;
        }
    }
    for (const double value : op.m_Diagonal)
    {
        if (std::isfinite(value) == false)
        {
            return std::nullopt;
        }
    }
    return op;
}

std::size_t ImplicitGridTransportOperator::GetSize() const
{
    return m_Count;
}

bool ImplicitGridTransportOperator::Apply(std::span<const double> input, std::span<double> output) const
{
    if (input.size() != m_Count || output.size() != m_Count)
    {
        return false;
    }
    std::ranges::copy(input, output.begin());
    for (std::size_t cell = 0; cell < m_Count; ++cell)
    {
        for (std::size_t axis = 0; axis < m_Extent.size(); ++axis)
        {
            const std::size_t face = cell * 3 + axis;
            if (m_FromCell[face] == 0.0 && m_FromNeighbor[face] == 0.0)
            {
                continue;
            }
            // 陽的経路と同じ AccumulateConservativeFlux で T·u を足し込み、符号を反転して A = I − T にします。
            double cellChange = 0.0;
            double neighborChange = 0.0;
            const std::size_t neighbor = cell + m_Stride[axis];
            AccumulateConservativeFlux({ m_FromCell[face], m_FromNeighbor[face] }, input[cell], input[neighbor],
                cellChange, neighborChange);
            output[cell] -= cellChange;
            output[neighbor] -= neighborChange;
        }
    }
    return true;
}

bool ImplicitGridTransportOperator::GetDiagonal(std::span<double> output) const
{
    if (output.size() != m_Count)
    {
        return false;
    }
    std::ranges::copy(m_Diagonal, output.begin());
    return true;
}

} // namespace Raven::ph::numerical
