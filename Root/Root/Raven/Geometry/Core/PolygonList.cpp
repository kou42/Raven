#include "Raven/Geometry/Core/PolygonList.h"
#include <algorithm>

namespace Raven::geometry
{
std::uint32_t PolygonList::GetFaceCount() const
{
    if (m_FaceStarts.empty() == true)
    {
        return 0;
    }
    return static_cast<std::uint32_t>(m_FaceStarts.size() - 1);
}

std::span<const std::uint32_t> PolygonList::GetFace(std::uint32_t face) const
{
    const std::uint32_t begin = m_FaceStarts[face];
    const std::uint32_t end = m_FaceStarts[face + 1];
    return std::span<const std::uint32_t>(m_Indices.data() + begin, end - begin);
}

void PolygonList::AddFace(std::span<const std::uint32_t> vertices)
{
    if (m_FaceStarts.empty() == true)
    {
        m_FaceStarts.push_back(0);
    }
    m_Indices.insert(m_Indices.end(), vertices.begin(), vertices.end());
    m_FaceStarts.push_back(static_cast<std::uint32_t>(m_Indices.size()));
}

PolygonList PolygonList::FromTriangles(std::span<const std::array<std::uint32_t, 3>> triangles)
{
    PolygonList polygons;
    polygons.m_Indices.reserve(triangles.size() * 3);
    polygons.m_FaceStarts.reserve(triangles.size() + 1);
    for (const auto& triangle : triangles)
    {
        polygons.AddFace(triangle);
    }
    return polygons;
}

GeometryResult<void> ValidatePolygonList(const PolygonList& polygons, std::uint32_t vertexCount)
{
    constexpr std::uint64_t limit = Index<VertexTag>::InvalidValue;
    if (vertexCount >= limit || polygons.m_Indices.size() >= limit || polygons.m_FaceStarts.size() >= limit)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    const auto& starts = polygons.m_FaceStarts;
    if (starts.empty() == true || starts.front() != 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument, 0);
    }
    for (std::size_t i = 1; i < starts.size(); ++i)
    {
        if (starts[i] < starts[i - 1] || starts[i] > polygons.m_Indices.size())
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, i);
        }
    }
    if (starts.back() != polygons.m_Indices.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument, starts.size() - 1);
    }

    // 範囲外の添字を先に全体で調べ、面内の重複検査が範囲外の値を扱わないようにします。
    for (std::size_t i = 0; i < polygons.m_Indices.size(); ++i)
    {
        if (polygons.m_Indices[i] >= vertexCount)
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, i);
        }
    }

    std::vector<std::uint32_t> sorted;
    const std::uint32_t faceCount = polygons.GetFaceCount();
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        const auto vertices = polygons.GetFace(face);
        if (vertices.size() < 3)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, face);
        }
        sorted.assign(vertices.begin(), vertices.end());
        std::sort(sorted.begin(), sorted.end());
        if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, face);
        }
    }
    return {};
}
}
