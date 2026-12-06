#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"

#include "Raven/Core/Containers/FlatHashMap.h"
#include "Raven/Core/Memory/HeapAllocator.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <limits>

namespace Raven::ph::numerical
{
namespace
{
constexpr auto MaxTileCount = (std::numeric_limits<std::size_t>::max)();

std::size_t Flatten(GridIndex index, GridIndex extent)
{
    return index[0] + static_cast<std::size_t>(extent[0]) *
        (index[1] + static_cast<std::size_t>(extent[1]) * index[2]);
}
}

struct SparseTileGrid::TileIndex
{
    // Map は外部所有の Allocator を借用するため、先に Map を破棄する宣言順にする。
    HeapAllocator m_Allocator;
    FlatHashMap<std::size_t, std::size_t> m_Slots{ m_Allocator };
};

SparseTileGrid::SparseTileGrid() : m_Index(std::make_unique<TileIndex>()) {}
SparseTileGrid::~SparseTileGrid() = default;
SparseTileGrid::SparseTileGrid(SparseTileGrid&& other) noexcept = default;
SparseTileGrid& SparseTileGrid::operator=(SparseTileGrid&& other) noexcept = default;

SparseTileGrid::SparseTileGrid(const SparseTileGrid& other)
    : m_TileExtent(other.m_TileExtent), m_ActiveTiles(other.m_ActiveTiles),
      m_ActiveSlots(other.m_ActiveSlots), m_FreeSlots(other.m_FreeSlots),
      m_Index(other.m_Index != nullptr ? std::make_unique<TileIndex>() : nullptr), m_Tiles(other.m_Tiles)
{
    if (m_Index != nullptr)
    {
        m_Index->m_Slots.reserve(m_ActiveTiles.size());
        for (std::size_t i = 0; i < m_ActiveTiles.size(); ++i)
        {
            m_Index->m_Slots.emplace(Flatten(m_ActiveTiles[i], m_TileExtent), m_ActiveSlots[i]);
        }
    }
}

SparseTileGrid& SparseTileGrid::operator=(const SparseTileGrid& other)
{
    if (this != &other)
    {
        *this = SparseTileGrid(other);
    }
    return *this;
}

std::optional<SparseTileGrid> SparseTileGrid::Create(GridIndex extent, std::span<const GridIndex> activeTiles)
{
    SparseTileGrid grid;
    std::size_t count = 1;
    for (std::size_t axis = 0; axis < extent.size(); ++axis)
    {
        if (extent[axis] == 0 || extent[axis] % TileWidth != 0 || count > MaxTileCount / (extent[axis] / TileWidth))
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
    grid.m_Index->m_Slots.reserve(activeTiles.size());
    grid.m_ActiveTiles.reserve(activeTiles.size());
    grid.m_ActiveSlots.reserve(activeTiles.size());
    grid.m_Tiles.reserve(activeTiles.size());
    for (const auto& tile : activeTiles)
    {
        if (grid.AddTile(tile) == false)
        {
            return std::nullopt;
        }
    }
    return grid;
}

std::optional<std::size_t> SparseTileGrid::FindTileKey(GridIndex tile) const
{
    if (m_Index == nullptr || tile[0] >= m_TileExtent[0] || tile[1] >= m_TileExtent[1] || tile[2] >= m_TileExtent[2])
    {
        return std::nullopt;
    }
    return Flatten(tile, m_TileExtent);
}

std::optional<std::size_t> SparseTileGrid::FindTile(GridIndex tile) const
{
    const auto key = FindTileKey(tile);
    if (key.has_value() == false)
    {
        return std::nullopt;
    }
    const auto* pSlot = m_Index->m_Slots.find(*key);
    return pSlot != nullptr ? std::optional(*pSlot) : std::nullopt;
}

bool SparseTileGrid::AddTile(GridIndex tile)
{
    const auto key = FindTileKey(tile);
    if (key.has_value() == false || m_Index->m_Slots.contains(*key))
    {
        return false;
    }
    const auto activeCount = m_ActiveTiles.size();
    const auto poolSize = m_Tiles.size();
    const bool hasFreeSlot = m_FreeSlots.empty() == false;
    const auto slot = hasFreeSlot ? m_FreeSlots.back() : poolSize;
    try
    {
        m_ActiveTiles.push_back(tile);
        m_ActiveSlots.push_back(slot);
        if (hasFreeSlot == false)
        {
            m_Tiles.emplace_back();
        }
        m_Index->m_Slots.emplace(*key, slot);
    }
    catch (...)
    {
        // 索引の挿入に失敗した場合も、座標列・出力順・既存データを維持する。
        m_ActiveTiles.resize(activeCount);
        m_ActiveSlots.resize(activeCount);
        m_Tiles.resize(poolSize);
        throw;
    }
    if (hasFreeSlot)
    {
        // 内部セルと全 halo を初期化し、以前の所有タイルの値を引き継がない。
        m_Tiles[slot].fill(0.0);
        m_FreeSlots.pop_back();
    }
    return true;
}

bool SparseTileGrid::RemoveTile(GridIndex tile)
{
    const auto key = FindTileKey(tile);
    if (key.has_value() == false)
    {
        return false;
    }
    const auto* pSlot = m_Index->m_Slots.find(*key);
    if (pSlot == nullptr)
    {
        return false;
    }
    const auto activeSlot = std::find(m_ActiveSlots.begin(), m_ActiveSlots.end(), *pSlot);
    // 拡張が必要な操作を先に実行し、失敗時には索引と出力順に手を加えない。
    m_FreeSlots.push_back(*pSlot);
    m_ActiveTiles.erase(m_ActiveTiles.begin() + (activeSlot - m_ActiveSlots.begin()));
    m_ActiveSlots.erase(activeSlot);
    m_Index->m_Slots.erase(*key);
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
                        m_Tiles[m_ActiveSlots[i]][Flatten(to, halo)] = adjacent.has_value() ? m_Tiles[*adjacent][Flatten(from, halo)] : background;
                    }
                }
            }
        }
    }
}

std::size_t SparseTileGrid::GetStorageBytes() const
{
    return GetIndexStorageBytes() + GetTileStorageBytes() + m_ActiveTiles.capacity() * sizeof(GridIndex) +
        (m_ActiveSlots.capacity() + m_FreeSlots.capacity()) * sizeof(std::size_t);
}

std::size_t SparseTileGrid::GetIndexStorageBytes() const
{
    return m_Index != nullptr ? m_Index->m_Allocator.GetUsedMemory() : 0;
}

std::size_t SparseTileGrid::GetTileStorageBytes() const
{
    return m_Tiles.capacity() * sizeof(Tile);
}

} // namespace Raven::ph::numerical
