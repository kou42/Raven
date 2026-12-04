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
        if (tile[0] >= grid.m_TileExtent[0] || tile[1] >= grid.m_TileExtent[1] || tile[2] >= grid.m_TileExtent[2])
        {
            return std::nullopt;
        }
        auto& entry = grid.m_Indices[Flatten(tile, grid.m_TileExtent)];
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

std::optional<std::size_t> SparseTileGrid::FindTile(GridIndex tile) const
{
    if (tile[0] >= m_TileExtent[0] || tile[1] >= m_TileExtent[1] || tile[2] >= m_TileExtent[2] || m_Indices.empty())
    {
        return std::nullopt;
    }
    const auto entry = m_Indices[Flatten(tile, m_TileExtent)];
    return entry == Inactive ? std::nullopt : std::optional(entry);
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

void SparseTileGrid::ExchangeHalo()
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
                        m_Tiles[i][Flatten(to, halo)] = adjacent.has_value() ? m_Tiles[*adjacent][Flatten(from, halo)] : 0.0;
                    }
                }
            }
        }
    }
}

bool SparseTileGrid::ApplyLaplacian(const GridPosition& spacing, std::span<TileValues> output)
{
    if (output.size() != m_Tiles.size())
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
    ExchangeHalo();
    constexpr std::size_t plane = HaloWidth * HaloWidth;
    for (std::size_t i = 0; i < m_Tiles.size(); ++i)
    {
        const auto& tile = m_Tiles[i];
        std::size_t sample = 0;
        for (std::size_t z = 1; z <= TileWidth; ++z)
        {
            for (std::size_t y = 1; y <= TileWidth; ++y)
            {
                const auto start = z * plane + y * HaloWidth;
                for (std::size_t x = 1; x <= TileWidth; ++x)
                {
                    const auto cell = start + x;
                    const double center = 2.0 * tile[cell];
                    output[i][sample++] = weight[0] * (tile[cell - 1] + tile[cell + 1] - center) +
                        weight[1] * (tile[cell - HaloWidth] + tile[cell + HaloWidth] - center) +
                        weight[2] * (tile[cell - plane] + tile[cell + plane] - center);
                }
            }
        }
    }
    return true;
}

std::size_t SparseTileGrid::GetStorageBytes() const
{
    return m_ActiveTiles.capacity() * sizeof(GridIndex) + m_Indices.capacity() * sizeof(std::size_t) +
        m_Tiles.capacity() * sizeof(Tile);
}

} // namespace Raven::ph::numerical
