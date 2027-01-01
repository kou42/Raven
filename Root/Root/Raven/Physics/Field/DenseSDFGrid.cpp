#include "Raven/Physics/Field/DenseSDFGrid.h"

#include <cmath>
#include <limits>

namespace Raven::ph
{
namespace
{
using math::Vec3;

bool IsFinite(Vec3 value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

std::size_t Index(const numerical::GridIndex& size, std::size_t x, std::size_t y, std::size_t z)
{
    return x + size[0] * (y + size[1] * z);
}
} // namespace

Vec3 DenseSDFGrid::GetCellCenter(std::uint32_t x, std::uint32_t y, std::uint32_t z) const
{
    return Origin + Vec3((static_cast<float>(x) + 0.5f) * Spacing.x,
        (static_cast<float>(y) + 0.5f) * Spacing.y, (static_cast<float>(z) + 0.5f) * Spacing.z);
}

std::size_t DenseSDFGrid::GetVoxelCount() const
{
    if (IsFinite(Origin) == false || IsFinite(Spacing) == false ||
        Spacing.x <= 0.0f || Spacing.y <= 0.0f || Spacing.z <= 0.0f)
    {
        return 0;
    }
    std::size_t count = 1;
    for (const auto dimension : Size)
    {
        // GPU側は32-bit byte offsetでReadback Bufferを参照します。
        if (dimension == 0 || count > (std::numeric_limits<std::uint32_t>::max() / sizeof(float)) / dimension)
        {
            return 0;
        }
        count *= dimension;
    }
    return IsFinite(GetCellCenter(Size[0] - 1, Size[1] - 1, Size[2] - 1)) ? count : 0;
}

std::optional<numerical::GridGeometry> DenseSDFGrid::TryGetNumericalGeometry() const
{
    if (GetVoxelCount() == 0)
    {
        return std::nullopt;
    }
    return numerical::GridGeometry::Create({ Origin.x, Origin.y, Origin.z },
        { Spacing.x, Spacing.y, Spacing.z }, { Size[0], Size[1], Size[2] });
}

std::optional<numerical::FieldView<const float>> DenseSDFGrid::TryGetDistanceView(std::span<const float> distances) const
{
    const auto geometry = TryGetNumericalGeometry();
    if (geometry.has_value() == false)
    {
        return std::nullopt;
    }
    const auto layout = numerical::GridLayout::Create(*geometry, numerical::GridPlacement::CellCentered);
    if (layout.has_value() == false || distances.size() != layout->GetSampleCount())
    {
        return std::nullopt;
    }
    return numerical::FieldView<const float>::Create(distances, *layout);
}

bool DenseSDFGrid::TryGetNormal(std::span<const float> distances, const numerical::GridIndex& cell,
    Vec3& normal) const
{
    const auto count = GetVoxelCount();
    if (count == 0 || distances.size() != count)
    {
        return false;
    }
    Vec3 gradient{};
    for (int axis = 0; axis < 3; ++axis)
    {
        if (cell[axis] == 0 || cell[axis] >= Size[axis] - 1)
        {
            return false;
        }
        auto lo = cell;
        auto hi = cell;
        --lo[axis];
        ++hi[axis];
        gradient[axis] = (distances[Index(Size, hi[0], hi[1], hi[2])] -
            distances[Index(Size, lo[0], lo[1], lo[2])]) / (2.0f * Spacing[axis]);
    }
    const float length = gradient.Length();
    if (std::isfinite(length) == false || length <= math::Epsilon)
    {
        return false;
    }
    normal = gradient / length;
    return true;
}

} // namespace Raven::ph
