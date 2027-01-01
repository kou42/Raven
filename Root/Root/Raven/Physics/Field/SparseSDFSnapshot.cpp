#include "Raven/Physics/Field/SparseSDFSnapshot.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph
{
namespace
{
using math::Vec3;
constexpr auto Width = SparseSDFSnapshot::TileWidth;
} // namespace

std::uint64_t SparseSDFSnapshot::GetGeneration() const { return m_Generation; }
std::size_t SparseSDFSnapshot::GetTileCount() const { return m_Tiles.size(); }
bool SparseSDFSnapshot::IsSigned() const { return m_Signed; }
const DenseSDFGrid& SparseSDFSnapshot::GetGrid() const { return m_Grid; }
std::size_t SparseSDFSnapshot::GetPayloadBytes() const
{
    return m_Tiles.size() * (sizeof(Tile) + sizeof(numerical::GridIndex));
}

bool SparseSDFSnapshot::TryGetSupportCell(const numerical::GridIndex& cell, float& distance) const
{
    for (std::size_t axis = 0; axis < cell.size(); ++axis)
    {
        if (cell[axis] >= m_Grid.Size[axis])
        {
            return false;
        }
    }
    const auto tile = m_Tiles.find({cell[0] / Width, cell[1] / Width, cell[2] / Width});
    if (tile == m_Tiles.end())
    {
        return false;
    }
    const float value = (*tile->second)[cell[0] % Width + Width * (cell[1] % Width + Width * (cell[2] % Width))];
    if (std::isfinite(value) == false || std::abs(value) > m_Support)
    {
        return false;
    }
    distance = value;
    return true;
}

bool SparseSDFSnapshot::TryGetCell(const numerical::GridIndex& cell, float& distance) const
{
    float value = 0.0f;
    if (TryGetSupportCell(cell, value) == false || std::abs(value) > m_Band)
    {
        return false;
    }
    distance = value;
    return true;
}

bool SparseSDFSnapshot::TrySample(Vec3 p, float& distance) const
{
    return Sample(p, distance) == SparseSDFSampleStatus::Valid;
}

SparseSDFSampleStatus SparseSDFSnapshot::Sample(Vec3 p, float& distance) const
{
    if (m_Grid.GetVoxelCount() == 0)
    {
        return SparseSDFSampleStatus::OutsideGrid;
    }
    numerical::GridIndex lo{}, hi{};
    Vec3 fraction{};
    const auto first = m_Grid.GetCellCenter(0, 0, 0);
    const auto last = m_Grid.GetCellCenter(m_Grid.Size[0] - 1, m_Grid.Size[1] - 1, m_Grid.Size[2] - 1);
    for (int axis = 0; axis < 3; ++axis)
    {
        if (std::isfinite(p[axis]) == false || p[axis] < first[axis] || p[axis] > last[axis])
        {
            return SparseSDFSampleStatus::OutsideGrid;
        }
        // world-space側で領域を判定済みです。逆変換の端で生じる丸めだけを吸収します。
        const double coordinate = std::clamp(
            (static_cast<double>(p[axis]) - m_Grid.Origin[axis]) / m_Grid.Spacing[axis] - 0.5,
            0.0, static_cast<double>(m_Grid.Size[axis] - 1));
        lo[axis] = static_cast<std::uint32_t>(coordinate);
        hi[axis] = std::min(lo[axis] + 1u, m_Grid.Size[axis] - 1);
        fraction[axis] = static_cast<float>(coordinate - lo[axis]);
    }
    float value = 0.0f;
    for (auto z : {0, 1})
    {
        for (auto y : {0, 1})
        {
            for (auto x : {0, 1})
            {
                const float weight = (x ? fraction.x : 1.0f - fraction.x) *
                    (y ? fraction.y : 1.0f - fraction.y) * (z ? fraction.z : 1.0f - fraction.z);
                if (weight == 0.0f)
                {
                    continue;
                }
                float sample = 0.0f;
                if (TryGetSupportCell({x ? hi[0] : lo[0], y ? hi[1] : lo[1], z ? hi[2] : lo[2]}, sample) == false)
                {
                    return SparseSDFSampleStatus::MissingSupport;
                }
                value += sample * weight;
            }
        }
    }
    if (std::abs(value) > m_Band)
    {
        return SparseSDFSampleStatus::OutsideBand;
    }
    distance = value;
    return SparseSDFSampleStatus::Valid;
}

} // namespace Raven::ph
