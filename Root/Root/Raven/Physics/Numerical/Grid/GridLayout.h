#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"

#include <cstddef>

namespace Raven::ph::numerical
{

enum class GridPlacement { CellCentered, FaceCentered, EdgeCentered };
enum class GridAxis : std::uint8_t { X, Y, Z };
using GridStrides = std::array<std::size_t, 3>;

class GridLayout
{
public:
    // Face は法線方向に、Edge は接線と直交する方向にサンプルを1個追加する。
    // Cell は軸指定を省略する。Face / Edge は成分の軸を必ず指定する。
    static std::optional<GridLayout> Create(const GridGeometry& geometry, GridPlacement placement,
        std::optional<GridAxis> axis = std::nullopt);

    const GridIndex& GetExtent() const;
    const GridStrides& GetContiguousStrides() const;
    const GridPosition& GetSampleOffset() const;
    std::size_t GetSampleCount() const;
    std::optional<std::size_t> FindIndex(const GridIndex& index) const;

private:
    GridLayout(GridIndex extent, GridStrides strides, GridPosition offset, std::size_t count);

    GridIndex m_Extent;
    GridStrides m_Strides;
    GridPosition m_Offset;
    std::size_t m_Count;
};

} // namespace Raven::ph::numerical
