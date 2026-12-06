#include "Raven/Physics/Numerical/Operators/Stencil/Laplacian7Point.h"
#include "Raven/Physics/Numerical/Boundary/InactiveTilePolicy.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"

#include <cmath>

namespace Raven::ph::numerical
{

void ApplyLaplacian7Point(TileView tile, const GridPosition& weight, std::span<double, TileView::SampleCount> output)
{
    const auto values = tile.GetSamples();
    constexpr std::size_t row = TileView::StorageWidth;
    constexpr std::size_t plane = row * row;

    std::size_t sample = 0;
    for (std::size_t z = 1; z <= TileView::TileWidth; ++z)
    {
        for (std::size_t y = 1; y <= TileView::TileWidth; ++y)
        {
            const auto start = z * plane + y * row;
            for (std::size_t x = 1; x <= TileView::TileWidth; ++x)
            {
                const auto cell = start + x;
                const double center = 2.0 * values[cell];
                output[sample++] = weight[0] * (values[cell - 1] + values[cell + 1] - center) +
                    weight[1] * (values[cell - row] + values[cell + row] - center) +
                    weight[2] * (values[cell - plane] + values[cell + plane] - center);
            }
        }
    }
}

// 互換入口は Operators に置き、格子ストレージからステンシルへの依存を作らない。
bool SparseTileGrid::ApplyLaplacian(const GridPosition& spacing, std::span<TileValues> output)
{
    if (output.size() != m_ActiveSlots.size())
    {
        return false;
    }
    GridPosition weight{};
    for (std::size_t axis = 0; axis < weight.size(); ++axis)
    {
        weight[axis] = (1.0 / spacing[axis]) / spacing[axis];
        if (spacing[axis] <= 0.0 || std::isfinite(weight[axis]) == false || weight[axis] <= 0.0)
        {
            return false;
        }
    }

    ExchangeHalo(ZeroSparseTileBackground::s_Value);
    for (std::size_t i = 0; i < m_ActiveSlots.size(); ++i)
    {
        ApplyLaplacian7Point(TileView(m_Tiles[m_ActiveSlots[i]]), weight, output[i]);
    }
    return true;
}

} // namespace Raven::ph::numerical
