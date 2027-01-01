#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Physics/Numerical/Grid/TileView.h"

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace Raven
{
class Allocator;
}

namespace Raven::ph::numerical
{

// active tile を保持する CPU 参照実装。inactive tile と領域外のサンプルはゼロ。
class SparseTileGrid
{
public:
    static constexpr std::uint32_t TileWidth = TileView::TileWidth;
    static constexpr std::size_t SamplesPerTile = TileView::SampleCount;
    using TileValues = std::array<double, SamplesPerTile>;

    static constexpr std::size_t FacesPerTileAxis = (TileWidth + 1) * TileWidth * TileWidth;
    // 成分順は X/Y/Z。各成分は X 最速で、その成分の軸だけ TileWidth + 1 面を持つ。
    using FaceTileValues = std::array<std::array<double, FacesPerTileAxis>, 3>;

    // extent はタイル幅の倍数。activeTiles はタイル座標で、出力順も同じ。
    static std::optional<SparseTileGrid> Create(GridIndex extent, std::span<const GridIndex> activeTiles);
    // 索引のAllocatorを共有所有する。nullptr は標準確保。コピーは独立データだが注入先の寿命を共有。
    // 使用中の Reset は禁止。同一Allocatorを複数Gridで同時変更する場合は呼出側が同期する。
    static std::optional<SparseTileGrid> Create(GridIndex extent, std::span<const GridIndex> activeTiles,
        std::shared_ptr<Allocator> allocator);
    // タイル座標で変更する。演算中は変更せず、演算前に必要なタイルを揃える。
    // 追加は末尾へゼロ初期化し、削除は残るタイルの相対順を保つ。
    bool AddTile(GridIndex tile);
    bool RemoveTile(GridIndex tile);
    // 非所有参照。active 集合を変更した場合は取り直す。出力もこの順序と件数に合わせる。
    std::span<const GridIndex> GetActiveTiles() const;
    SparseTileGrid(const SparseTileGrid& other);
    SparseTileGrid& operator=(const SparseTileGrid& other);
    SparseTileGrid(SparseTileGrid&& other) noexcept;
    SparseTileGrid& operator=(SparseTileGrid&& other) noexcept;
    ~SparseTileGrid();

    bool Set(GridIndex cell, double value);
    double Sample(GridIndex cell) const;
    // アクティブ順の番号で内部セルを X 最速にコピーする。範囲外は出力を保持する。
    bool CopyActiveTileValues(std::size_t activeIndex, TileValues& output) const;
    // 7 点ステンシルに必要な面 halo を更新してから、active tile だけに出力する。
    bool ApplyLaplacian(const GridPosition& spacing, std::span<TileValues> output);
    // 各面の正軸方向の勾配。領域外と inactive のセルはゼロ背景を使う。
    bool ApplyGradient(const GridPosition& spacing, std::span<FaceTileValues> output);
    // 面入力は active 順。隣接タイルの共有面には両方に同じ正軸方向の値を渡す。
    // inactive や領域外との境界面の値は呼び出し側が設定する。
    bool ApplyDivergence(const GridPosition& spacing, std::span<const FaceTileValues> faces,
        std::span<TileValues> output) const;
    // MAC 面速度をセル中心へ平均し、上流のセル値を三線形補間する。
    // 面入力とセル出力は active 順。欠損セルと領域外はゼロ背景。
    // 不正入力や出発点の計算失敗時は出力を保持する。
    bool AdvectScalar(const GridPosition& spacing, double dt, std::span<const FaceTileValues> velocity,
        std::span<TileValues> output) const;
    std::size_t GetStorageBytes() const;
    std::size_t GetIndexStorageBytes() const;
    std::size_t GetTileStorageBytes() const;

private:
    static constexpr std::uint32_t HaloWidth = TileView::StorageWidth;
    using Tile = std::array<double, TileView::StorageCount>;

    struct TileIndex;
    explicit SparseTileGrid(std::unique_ptr<TileIndex> index);
    static std::optional<SparseTileGrid> CreateWithIndex(GridIndex extent, std::span<const GridIndex> activeTiles,
        std::unique_ptr<TileIndex> index);
    std::optional<std::size_t> FindTileKey(GridIndex tile) const;
    std::optional<std::size_t> FindTile(GridIndex tile) const;
    // 面の隣接セルをコピーし、空の面を呼び出し側の背景値で埋める。
    void ExchangeHalo(double background);
    std::optional<std::size_t> FindAdjacentTile(GridIndex tile, std::size_t axis, bool isUpper) const;

    enum class HaloState { RefreshAll, DirtyFaces, Clean };

    GridIndex m_TileExtent{};
    std::vector<GridIndex> m_ActiveTiles;
    // 出力順と物理格納先を分離し、削除で大きな Tile を移動させない。
    std::vector<std::size_t> m_ActiveSlots;
    std::vector<std::size_t> m_FreeSlots;
    std::unique_ptr<TileIndex> m_Index;
    std::vector<Tile> m_Tiles;
    // スロットごとに受信面を記録する。アクティブ集合が変わったときは全受信面を取り直す。
    std::vector<std::uint8_t> m_DirtyFaces;
    HaloState m_HaloState = HaloState::RefreshAll;
};

} // namespace Raven::ph::numerical
