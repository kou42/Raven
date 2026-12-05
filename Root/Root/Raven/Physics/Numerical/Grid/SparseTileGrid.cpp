#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"

#include <cmath>
#include <limits>

namespace Raven::ph::numerical
{
namespace
{
constexpr auto Inactive = (std::numeric_limits<std::size_t>::max)();

std::size_t Flatten(GridIndex index, GridIndex extent)
{
    return index[0] + static_cast<std::size_t>(extent[0]) *
        (index[1] + static_cast<std::size_t>(extent[1]) * index[2]);
}
}

std::optional<SparseTileGrid> SparseTileGrid::Create(GridIndex extent, std::span<const GridIndex> activeTiles)
{
    SparseTileGrid grid;
    std::size_t count = 1;
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (extent[axis] == 0 || extent[axis] % TileWidth != 0 || count > Inactive / (extent[axis] / TileWidth))
        {
            return std::nullopt;
        }
        grid.m_TileExtent[axis] = extent[axis] / TileWidth;
        count *= grid.m_TileExtent[axis];
    }
    if (activeTiles.size() > count)
    {
        return std::nullopt;
    }
    grid.m_Indices.assign(count, Inactive);
    for (std::size_t i = 0; i < activeTiles.size(); ++i)
    {
        const auto& tile = activeTiles[i];
        const auto slot = grid.FindTileSlot(tile);
        if (slot.has_value() == false)
        {
            return std::nullopt;
        }
        auto& entry = grid.m_Indices[*slot];
        if (entry != Inactive)
        {
            return std::nullopt;
        }
        entry = i;
    }
    grid.m_ActiveTiles.assign(activeTiles.begin(), activeTiles.end());
    grid.m_Tiles.resize(activeTiles.size());
    return grid;
}

std::optional<std::size_t> SparseTileGrid::FindTileSlot(GridIndex tile) const
{
    if (tile[0] >= m_TileExtent[0] || tile[1] >= m_TileExtent[1] || tile[2] >= m_TileExtent[2] || m_Indices.empty())
    {
        return std::nullopt;
    }
    return Flatten(tile, m_TileExtent);
}

std::optional<std::size_t> SparseTileGrid::FindTile(GridIndex tile) const
{
    const auto slot = FindTileSlot(tile);
    if (slot.has_value() == false || m_Indices[*slot] == Inactive)
    {
        return std::nullopt;
    }
    return m_Indices[*slot];
}

bool SparseTileGrid::AddTile(GridIndex tile)
{
    const auto slot = FindTileSlot(tile);
    if (slot.has_value() == false || m_Indices[*slot] != Inactive)
    {
        return false;
    }
    const auto index = m_Tiles.size();
    m_ActiveTiles.push_back(tile);
    try
    {
        m_Tiles.emplace_back();
    }
    catch (...)
    {
        // 2つの配列が揃うまでは索引を公開しない。確保失敗時も既存のセル値と順序を維持する。
        m_ActiveTiles.pop_back();
        throw;
    }
    m_Indices[*slot] = index;
    return true;
}

bool SparseTileGrid::RemoveTile(GridIndex tile)
{
    const auto slot = FindTileSlot(tile);
    if (slot.has_value() == false || m_Indices[*slot] == Inactive)
    {
        return false;
    }
    const auto index = m_Indices[*slot];
    const auto offset = static_cast<std::ptrdiff_t>(index);
    m_ActiveTiles.erase(m_ActiveTiles.begin() + offset);
    m_Tiles.erase(m_Tiles.begin() + offset);
    m_Indices[*slot] = Inactive;
    // 交換削除は出力順を変える。後続タイルを詰め、その範囲だけ索引を更新する。
    for (std::size_t i = index; i < m_ActiveTiles.size(); ++i)
    {
        m_Indices[Flatten(m_ActiveTiles[i], m_TileExtent)] = i;
    }
    return true;
}

std::span<const GridIndex> SparseTileGrid::GetActiveTiles() const
{
    return m_ActiveTiles;
}

bool SparseTileGrid::Set(GridIndex cell, double value)
{
    const auto tile = FindTile({ cell[0] / TileWidth, cell[1] / TileWidth, cell[2] / TileWidth });
    if (tile.has_value() == false || std::isfinite(value) == false)
    {
        return false;
    }
    constexpr GridIndex halo{ HaloWidth, HaloWidth, HaloWidth };
    m_Tiles[*tile][Flatten({ cell[0] % TileWidth + 1, cell[1] % TileWidth + 1, cell[2] % TileWidth + 1 }, halo)] = value;
    return true;
}

double SparseTileGrid::Sample(GridIndex cell) const
{
    const auto tile = FindTile({ cell[0] / TileWidth, cell[1] / TileWidth, cell[2] / TileWidth });
    constexpr GridIndex halo{ HaloWidth, HaloWidth, HaloWidth };
    return tile.has_value() ?
        m_Tiles[*tile][Flatten({ cell[0] % TileWidth + 1, cell[1] % TileWidth + 1, cell[2] % TileWidth + 1 }, halo)] : 0.0;
}

void SparseTileGrid::ExchangeHalo(double background)
{
    constexpr GridIndex halo{ HaloWidth, HaloWidth, HaloWidth };
    for (std::size_t i = 0; i < m_ActiveTiles.size(); ++i)
    {
        for (std::size_t axis = 0; axis < halo.size(); ++axis)
        {
            for (const bool upper : { false, true })
            {
                auto neighbor = m_ActiveTiles[i];
                std::optional<std::size_t> adjacent;
                if (upper)
                {
                    ++neighbor[axis];
                    adjacent = FindTile(neighbor);
                }
                else if (neighbor[axis] > 0)
                {
                    --neighbor[axis];
                    adjacent = FindTile(neighbor);
                }
                GridIndex to{};
                to[axis] = upper ? HaloWidth - 1 : 0;
                const auto a = (axis + 1) % 3;
                const auto b = (axis + 2) % 3;
                for (to[a] = 1; to[a] <= TileWidth; ++to[a])
                {
                    for (to[b] = 1; to[b] <= TileWidth; ++to[b])
                    {
                        auto from = to;
                        from[axis] = upper ? 1 : TileWidth;
                        m_Tiles[i][Flatten(to, halo)] = adjacent.has_value() ? m_Tiles[*adjacent][Flatten(from, halo)] : background;
                    }
                }
            }
        }
    }
}

std::size_t SparseTileGrid::GetStorageBytes() const
{
    return m_ActiveTiles.capacity() * sizeof(GridIndex) + m_Indices.capacity() * sizeof(std::size_t) +
        m_Tiles.capacity() * sizeof(Tile);
}

} // namespace Raven::ph::numerical
