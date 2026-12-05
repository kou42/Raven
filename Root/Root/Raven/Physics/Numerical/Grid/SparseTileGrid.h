#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Physics/Numerical/Grid/TileView.h"

#include <cstddef>
#include <span>
#include <vector>

namespace Raven::ph::numerical
{

// 固定 active tile の CPU 参照実装。inactive tile と領域外のサンプルはゼロ。
class SparseTileGrid
{
public:
    static constexpr std::uint32_t TileWidth = TileView::TileWidth;
    static constexpr std::size_t SamplesPerTile = TileView::SampleCount;
    using TileValues = std::array<double, SamplesPerTile>;

    // extent はタイル幅の倍数。activeTiles はタイル座標で、出力順も同じ。
    static std::optional<SparseTileGrid> Create(GridIndex extent, std::span<const GridIndex> activeTiles);
    bool Set(GridIndex cell, double value);
    double Sample(GridIndex cell) const;
    // 7 点ステンシルに必要な面 halo を更新してから、active tile だけに出力する。
    bool ApplyLaplacian(const GridPosition& spacing, std::span<TileValues> output);
    std::size_t GetStorageBytes() const;

private:
    static constexpr std::uint32_t HaloWidth = TileView::StorageWidth;
    using Tile = std::array<double, TileView::StorageCount>;

    SparseTileGrid() = default;
    std::optional<std::size_t> FindTile(GridIndex tile) const;
    // 面の隣接セルをコピーし、空の面を呼び出し側の背景値で埋める。
    void ExchangeHalo(double background);

    GridIndex m_TileExtent{};
    std::vector<GridIndex> m_ActiveTiles;
    std::vector<std::size_t> m_Indices;
    std::vector<Tile> m_Tiles;
};

} // namespace Raven::ph::numerical
