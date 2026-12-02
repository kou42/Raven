#include "Raven/Physics/Numerical/Grid/GridLayout.h"

#include <limits>

namespace Raven::ph::numerical
{

GridLayout::GridLayout(GridIndex extent, GridStrides strides, GridPosition offset, std::size_t count)
    : m_Extent(extent), m_Strides(strides), m_Offset(offset), m_Count(count)
{
}

std::optional<GridLayout> GridLayout::Create(const GridGeometry& geometry, GridPlacement placement,
    std::optional<GridAxis> axis)
{
    switch (placement)
    {
    case GridPlacement::CellCentered:
        if (axis.has_value())
        {
            return std::nullopt;
        }
        break;
    case GridPlacement::FaceCentered:
    case GridPlacement::EdgeCentered:
        if (axis.has_value() == false || static_cast<std::size_t>(*axis) >= GridIndex{}.size())
        {
            return std::nullopt;
        }
        break;
    default:
        return std::nullopt;
    }

    auto extent = geometry.GetExtent();
    GridStrides strides{};
    GridPosition offset{ 0.5, 0.5, 0.5 };
    std::size_t count = 1;
    for (std::size_t dimension = 0; dimension < extent.size(); ++dimension)
    {
        if (axis.has_value())
        {
            const bool isComponentAxis = dimension == static_cast<std::size_t>(*axis);
            const bool isBoundarySample = placement == GridPlacement::FaceCentered ? isComponentAxis : isComponentAxis == false;
            if (isBoundarySample)
            {
                if (extent[dimension] == std::numeric_limits<std::uint32_t>::max())
                {
                    return std::nullopt;
                }
                ++extent[dimension];
                offset[dimension] = 0.0;
            }
        }
        if (count > std::numeric_limits<std::size_t>::max() / extent[dimension])
        {
            return std::nullopt;
        }
        strides[dimension] = count;
        count *= extent[dimension];
    }
    return GridLayout(extent, strides, offset, count);
}

const GridIndex& GridLayout::GetExtent() const { return m_Extent; }
const GridStrides& GridLayout::GetContiguousStrides() const { return m_Strides; }
const GridPosition& GridLayout::GetSampleOffset() const { return m_Offset; }
std::size_t GridLayout::GetSampleCount() const { return m_Count; }

std::optional<std::size_t> GridLayout::FindIndex(const GridIndex& index) const
{
    std::size_t linear = 0;
    for (std::size_t axis = 0; axis < index.size(); ++axis)
    {
        if (index[axis] >= m_Extent[axis])
        {
            return std::nullopt;
        }
        linear += index[axis] * m_Strides[axis];
    }
    return linear;
}

} // namespace Raven::ph::numerical
