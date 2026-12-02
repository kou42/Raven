#include "Raven/Physics/Numerical/Grid/GridGeometry.h"

#include <cmath>

namespace Raven::ph::numerical
{

GridGeometry::GridGeometry(GridPosition origin, GridPosition spacing, GridIndex extent, GridPosition upper)
    : m_Origin(origin), m_Spacing(spacing), m_Extent(extent), m_Upper(upper)
{
}

std::optional<GridGeometry> GridGeometry::Create(GridPosition origin, GridPosition spacing, GridIndex extent)
{
    GridPosition upper{};
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (std::isfinite(origin[axis]) == false || std::isfinite(spacing[axis]) == false ||
            spacing[axis] <= 0.0 || extent[axis] == 0)
        {
            return std::nullopt;
        }
        upper[axis] = origin[axis] + spacing[axis] * extent[axis];
        const double firstCenter = origin[axis] + spacing[axis] * 0.5;
        const double lastCenter = origin[axis] + spacing[axis] * (extent[axis] - 0.5);
        // 端の中心が境界と同じ double に丸められる格子では、セル所属を一意に扱えない。
        if (std::isfinite(upper[axis]) == false || firstCenter <= origin[axis] || lastCenter >= upper[axis])
        {
            return std::nullopt;
        }
    }
    return GridGeometry(origin, spacing, extent, upper);
}

const GridPosition& GridGeometry::GetOrigin() const { return m_Origin; }
const GridPosition& GridGeometry::GetSpacing() const { return m_Spacing; }
const GridIndex& GridGeometry::GetExtent() const { return m_Extent; }

GridPosition GridGeometry::GridToWorld(const GridPosition& position) const
{
    GridPosition world{};
    for (std::size_t axis = 0; axis < world.size(); ++axis)
    {
        world[axis] = m_Origin[axis] + position[axis] * m_Spacing[axis];
    }
    return world;
}

GridPosition GridGeometry::WorldToGrid(const GridPosition& position) const
{
    GridPosition grid{};
    for (std::size_t axis = 0; axis < grid.size(); ++axis)
    {
        grid[axis] = (position[axis] - m_Origin[axis]) / m_Spacing[axis];
    }
    return grid;
}

std::optional<GridIndex> GridGeometry::FindCell(const GridPosition& position) const
{
    const auto grid = WorldToGrid(position);
    GridIndex cell{};
    for (std::size_t axis = 0; axis < cell.size(); ++axis)
    {
        if (std::isfinite(position[axis]) == false || position[axis] < m_Origin[axis] || position[axis] >= m_Upper[axis])
        {
            return std::nullopt;
        }
        // 上端直前の点でも、原点を引くと解像度ちょうどへ丸められることがある。
        auto index = grid[axis] >= m_Extent[axis] ? m_Extent[axis] - 1 : static_cast<std::uint32_t>(grid[axis]);
        // 内部境界でも逆変換の丸めが起きるため、順変換と同じ式で隣接セルを判定する。
        if (index > 0 && position[axis] < m_Origin[axis] + index * m_Spacing[axis])
        {
            --index;
        }
        else if (index < m_Extent[axis] - 1 && position[axis] >= m_Origin[axis] + (index + 1) * m_Spacing[axis])
        {
            ++index;
        }
        cell[axis] = index;
    }
    return cell;
}

} // namespace Raven::ph::numerical
