#include "Raven/Physics/Numerical/Interpolation/GridSampling.h"
#include "Raven/Physics/Numerical/Interpolation/Interpolation.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph::numerical
{

std::optional<double> SampleGridTrilinear(const FieldView<const double>& view,
    const GridPosition& position, const GridIndex& periods)
{
    const auto& layout = view.GetLayout();
    GridIndex low{};
    GridIndex high{};
    GridPosition fraction{};
    for (std::size_t axis = 0; axis < low.size(); ++axis)
    {
        double coordinate = position[axis] - layout.GetSampleOffset()[axis];
        const auto extent = layout.GetExtent()[axis];
        const auto period = periods[axis];
        if (std::isfinite(coordinate) == false || period > extent)
        {
            return std::nullopt;
        }
        if (period > 0)
        {
            coordinate = std::fmod(coordinate, static_cast<double>(period));
            if (coordinate < 0.0)
            {
                coordinate += period;
            }
            if (coordinate >= period)
            {
                coordinate = 0.0;
            }
            low[axis] = static_cast<std::uint32_t>(coordinate);
            high[axis] = (low[axis] + 1) % period;
        }
        else
        {
            coordinate = std::clamp(coordinate, 0.0, static_cast<double>(extent - 1));
            low[axis] = static_cast<std::uint32_t>(coordinate);
            high[axis] = std::min(low[axis] + 1, extent - 1);
        }
        fraction[axis] = coordinate - low[axis];
    }

    // X、Y、Z の順に補間する。周期軸は period 以降の重複面を参照しない。
    const std::array values{
        *view.TryGet({ low[0], low[1], low[2] }), *view.TryGet({ high[0], low[1], low[2] }),
        *view.TryGet({ low[0], high[1], low[2] }), *view.TryGet({ high[0], high[1], low[2] }),
        *view.TryGet({ low[0], low[1], high[2] }), *view.TryGet({ high[0], low[1], high[2] }),
        *view.TryGet({ low[0], high[1], high[2] }), *view.TryGet({ high[0], high[1], high[2] }) };
    return InterpolateTrilinear(values, fraction[0], fraction[1], fraction[2]);
}

} // namespace Raven::ph::numerical
