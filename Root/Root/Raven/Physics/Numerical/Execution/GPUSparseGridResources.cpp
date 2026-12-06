#include "Raven/Physics/Numerical/Execution/GPUSparseGridResources.h"

#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"

#include <cmath>
#include <limits>
#include <utility>

namespace Raven::ph::numerical
{
namespace
{
constexpr std::size_t CoordinatesPerTile = 3;
constexpr std::size_t CoordinateBytesPerTile = CoordinatesPerTile * sizeof(std::uint32_t);
constexpr std::size_t ValueBytesPerTile = SparseTileGrid::SamplesPerTile * sizeof(float);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
}

GPUSparseGridResources::GPUSparseGridResources(std::size_t tileCount, Ref<RHIComputeResource> coordinates,
    Ref<RHIComputeResource> values)
    : m_TileCount(tileCount), m_Coordinates(std::move(coordinates)), m_Values(std::move(values))
{
}

std::optional<GPUSparseGridResources> GPUSparseGridResources::Prepare(const SparseTileGrid& grid,
    RHIComputeCommandEncoder& encoder, const RHIComputeCapabilities& capabilities)
{
    const auto active = grid.GetActiveTiles();
    const auto count = active.size();
    if (encoder.CanPrepareResources() == false || count == 0 ||
        count > std::numeric_limits<std::size_t>::max() / (CoordinateBytesPerTile + ValueBytesPerTile) ||
        count > capabilities.MaxStorageBufferBytes / CoordinateBytesPerTile ||
        count > capabilities.MaxStorageBufferBytes / ValueBytesPerTile)
    {
        return std::nullopt;
    }

    std::vector<std::uint32_t> coordinates;
    coordinates.reserve(count * CoordinatesPerTile);
    std::vector<float> values;
    values.reserve(count * SparseTileGrid::SamplesPerTile);
    SparseTileGrid::TileValues tileValues{};
    constexpr double floatMax = std::numeric_limits<float>::max();
    for (std::size_t tile = 0; tile < count; ++tile)
    {
        coordinates.insert(coordinates.end(), active[tile].begin(), active[tile].end());
        if (grid.CopyActiveTileValues(tile, tileValues) == false)
        {
            return std::nullopt;
        }
        for (const double value : tileValues)
        {
            if (std::isfinite(value) == false || std::abs(value) > floatMax)
            {
                return std::nullopt;
            }
            values.push_back(static_cast<float>(value));
        }
    }

    // 両方の準備が成功するまで公開しない。後続の失敗時も座標バッファは一時参照の破棄で解放される。
    auto gpuCoordinates = encoder.CreateStorageBuffer(count * CoordinateBytesPerTile, coordinates.data());
    if (gpuCoordinates == nullptr)
    {
        return std::nullopt;
    }
    auto gpuValues = encoder.CreateStorageBuffer(count * ValueBytesPerTile, values.data());
    if (gpuValues == nullptr)
    {
        return std::nullopt;
    }
    return GPUSparseGridResources(count, std::move(gpuCoordinates), std::move(gpuValues));
}

std::size_t GPUSparseGridResources::GetTileCount() const { return m_TileCount; }
std::size_t GPUSparseGridResources::GetCoordinateBytes() const { return m_TileCount * CoordinateBytesPerTile; }
std::size_t GPUSparseGridResources::GetValueBytes() const { return m_TileCount * ValueBytesPerTile; }
const Ref<RHIComputeResource>& GPUSparseGridResources::GetCoordinates() const { return m_Coordinates; }
const Ref<RHIComputeResource>& GPUSparseGridResources::GetValues() const { return m_Values; }

} // namespace Raven::ph::numerical
