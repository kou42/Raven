#include "Raven/Physics/Numerical/Transport/GridTransport.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Raven::ph::numerical
{

GridTransportResult ComputeClosedGridTransport(GridIndex extent, GridPosition spacing, double dt,
    GridPosition diffusion, std::span<const double> values, std::span<const math::Vec3> positiveFaceVelocity)
{
    std::array<std::size_t, 3> stride{};
    std::size_t count = 1;
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (extent[axis] == 0 || count > std::numeric_limits<std::size_t>::max() / extent[axis] ||
            std::isfinite(spacing[axis]) == false || spacing[axis] <= 0.0 ||
            (extent[axis] > 1 && (std::isfinite(diffusion[axis]) == false || diffusion[axis] < 0.0)))
        {
            return {};
        }
        stride[axis] = count;
        count *= extent[axis];
    }
    if (values.size() != count || std::isfinite(dt) == false || dt <= 0.0 ||
        (positiveFaceVelocity.empty() == false && positiveFaceVelocity.size() != count))
    {
        return {};
    }

    std::vector<double> change(count);
    std::vector<double> outgoing(count);
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        if (std::isfinite(values[cell]) == false)
        {
            return {};
        }
        for (std::size_t axis = 0; axis < extent.size(); ++axis)
        {
            if ((cell / stride[axis]) % extent[axis] + 1 == extent[axis])
            {
                continue;
            }
            const auto neighbor = cell + stride[axis];
            const double speed = positiveFaceVelocity.empty() ? 0.0 : positiveFaceVelocity[cell][static_cast<int>(axis)];
            if (std::isfinite(speed) == false)
            {
                return {};
            }
            const double flow = dt * speed / spacing[axis];
            if (std::isfinite(flow) == false)
            {
                return { GridTransportStatus::UnstableStep, {} };
            }
            const double fromCell = diffusion[axis] + std::max(0.0, flow);
            const double fromNeighbor = diffusion[axis] + std::max(0.0, -flow);
            outgoing[cell] += fromCell;
            outgoing[neighbor] += fromNeighbor;
            // 一つの面で計算した移動量を両セルへ逆符号で適用し、閉領域の総量を保存する。
            const double transfer = fromCell * values[cell] - fromNeighbor * values[neighbor];
            change[cell] -= transfer;
            change[neighbor] += transfer;
        }
    }

    for (std::size_t cell = 0; cell < count; ++cell)
    {
        // 上流移流と拡散を合わせたセルからの流出が、元の量を超えない条件。
        if (outgoing[cell] > 1.0)
        {
            return { GridTransportStatus::UnstableStep, {} };
        }
        if (std::isfinite(change[cell]) == false)
        {
            return {};
        }
    }
    return { GridTransportStatus::Advanced, std::move(change) };
}

} // namespace Raven::ph::numerical
