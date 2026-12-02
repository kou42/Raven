#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace Raven::ph::numerical
{

using GridIndex = std::array<std::uint32_t, 3>;
using GridPosition = std::array<double, 3>;

class GridGeometry
{
public:
    static std::optional<GridGeometry> Create(GridPosition origin, GridPosition spacing, GridIndex extent);

    const GridPosition& GetOrigin() const;
    const GridPosition& GetSpacing() const;
    const GridIndex& GetExtent() const;

    // 格子座標の整数値はセル境界、各軸の +0.5 はセル中心を表す。
    GridPosition GridToWorld(const GridPosition& position) const;
    GridPosition WorldToGrid(const GridPosition& position) const;

    // 領域は [原点, 上端)。上端は面サンプルとして使用できるがセルには所属しない。
    std::optional<GridIndex> FindCell(const GridPosition& position) const;

private:
    GridGeometry(GridPosition origin, GridPosition spacing, GridIndex extent, GridPosition upper);

    GridPosition m_Origin;
    GridPosition m_Spacing;
    GridIndex m_Extent;
    GridPosition m_Upper;
};

} // namespace Raven::ph::numerical
