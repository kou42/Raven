#include "Raven/Physics/Collision/Geometry/TriangleMeshView.h"

#include <cmath>

namespace Raven::ph
{
namespace
{
bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
} // namespace

TriangleMeshView::TriangleMeshView(std::span<const math::Vec3> positions, std::span<const uint32_t> indices)
    : m_pPositions(reinterpret_cast<const std::byte*>(positions.data())),
      m_VertexCount(positions.size()),
      m_Indices(indices)
{
}

bool TriangleMeshView::TryGetTriangle(std::size_t triangleIndex, TriangleIndices& outTriangle) const
{
    if (triangleIndex >= GetTriangleCount())
    {
        return false;
    }

    const std::size_t first = triangleIndex * 3u;
    TriangleIndices triangle{};
    if (m_Indices.empty() == false)
    {
        triangle.IndexA = m_Indices[first];
        triangle.IndexB = m_Indices[first + 1u];
        triangle.IndexC = m_Indices[first + 2u];
    }
    else
    {
        triangle.IndexA = static_cast<uint32_t>(first);
        triangle.IndexB = static_cast<uint32_t>(first + 1u);
        triangle.IndexC = static_cast<uint32_t>(first + 2u);
    }

    if (IsInRange(triangle) == false)
    {
        return false;
    }
    outTriangle = triangle;
    return true;
}

TriangleMeshInspection InspectTriangleMesh(const TriangleMeshView& mesh)
{
    TriangleMeshInspection result{};
    result.TriangleCount = mesh.GetTriangleCount();
    result.TrailingElementCount =
        (mesh.GetIndices().empty() == true ? mesh.GetVertexCount() : mesh.GetIndices().size()) % 3u;

    for (std::size_t index = 0u; index < result.TriangleCount; ++index)
    {
        TriangleIndices triangle{};
        if (mesh.TryGetTriangle(index, triangle) == false)
        {
            ++result.OutOfRangeTriangleCount;
            continue;
        }

        const math::Vec3& a = mesh.GetPosition(triangle.IndexA);
        const math::Vec3& b = mesh.GetPosition(triangle.IndexB);
        const math::Vec3& c = mesh.GetPosition(triangle.IndexC);
        if (IsFinite(a) == false || IsFinite(b) == false || IsFinite(c) == false)
        {
            ++result.NonFiniteTriangleCount;
            continue;
        }

        if (math::Vec3::Cross(b - a, c - a).LengthSq() <= 1.0e-12f)
        {
            ++result.DegenerateTriangleCount;
        }
    }
    return result;
}

} // namespace Raven::ph
