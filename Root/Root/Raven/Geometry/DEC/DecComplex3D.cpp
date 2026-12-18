#include "Raven/Geometry/DEC/DecComplex3D.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace Raven::geometry
{
namespace
{
using Entry = math::SparseMatrix<double>::Entry;
using EdgeKey = std::array<std::uint32_t, 2>;
using FaceKey = std::array<std::uint32_t, 3>;

constexpr std::size_t IndexLimit = std::numeric_limits<std::uint32_t>::max();

EdgeKey MakeEdgeKey(std::uint32_t first, std::uint32_t second)
{
    return {std::min(first, second), std::max(first, second)};
}

// 3 頂点を昇順に並べ替え、その置換の符号（偶置換 +1、奇置換 −1）を返します。
struct SortedFace
{
    FaceKey m_Key{};
    int m_Sign = 1;
};

SortedFace SortFace(std::uint32_t first, std::uint32_t second, std::uint32_t third)
{
    SortedFace sorted;
    sorted.m_Key = {first, second, third};
    // 3 要素の挿入ソートで、交換のたびに符号を反転します（交換の回数の偶奇 = 置換の偶奇）。
    for (std::size_t i = 1; i < 3; ++i)
    {
        for (std::size_t j = i; j > 0 && sorted.m_Key[j - 1] > sorted.m_Key[j]; --j)
        {
            std::swap(sorted.m_Key[j - 1], sorted.m_Key[j]);
            sorted.m_Sign = -sorted.m_Sign;
        }
    }
    return sorted;
}

template<class TKey>
std::uint32_t FindIndex(const std::vector<TKey>& keys, const TKey& key)
{
    // keys は昇順・重複なしで、key は必ず含まれます（同じセルの集合から作ったため）。
    return static_cast<std::uint32_t>(std::lower_bound(keys.begin(), keys.end(), key) - keys.begin());
}
}

GeometryResult<DecComplex3D> DecComplex3D::Build(const TetMesh& mesh)
{
    const std::size_t cellCount = mesh.m_Cells.size();
    if (cellCount == 0)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    if (mesh.m_Points.size() >= IndexLimit || cellCount >= IndexLimit / 6)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    const std::uint32_t vertexCount = static_cast<std::uint32_t>(mesh.m_Points.size());
    for (std::size_t cell = 0; cell < cellCount; ++cell)
    {
        const TetVertices& vertices = mesh.m_Cells[cell];
        for (std::size_t i = 0; i < 4; ++i)
        {
            if (vertices[i] >= vertexCount)
            {
                return MakeGeometryError(GeometryStatus::IndexOutOfRange, cell);
            }
            for (std::size_t j = 0; j < i; ++j)
            {
                if (vertices[i] == vertices[j])
                {
                    return MakeGeometryError(GeometryStatus::DegenerateElement, cell);
                }
            }
        }
    }

    // 辺・三角形を全セルから集め、昇順に並べて重複を除きます。番号はこの並びの位置です。
    std::vector<EdgeKey> edgeKeys;
    edgeKeys.reserve(cellCount * 6);
    std::vector<FaceKey> faceKeys;
    faceKeys.reserve(cellCount * 4);
    for (const TetVertices& vertices : mesh.m_Cells)
    {
        for (std::size_t i = 0; i < 4; ++i)
        {
            for (std::size_t j = i + 1; j < 4; ++j)
            {
                edgeKeys.push_back(MakeEdgeKey(vertices[i], vertices[j]));
            }
        }
        for (std::size_t omitted = 0; omitted < 4; ++omitted)
        {
            std::array<std::uint32_t, 3> remaining{};
            std::size_t count = 0;
            for (std::size_t i = 0; i < 4; ++i)
            {
                if (i != omitted)
                {
                    remaining[count] = vertices[i];
                    ++count;
                }
            }
            faceKeys.push_back(SortFace(remaining[0], remaining[1], remaining[2]).m_Key);
        }
    }
    std::sort(edgeKeys.begin(), edgeKeys.end());
    edgeKeys.erase(std::unique(edgeKeys.begin(), edgeKeys.end()), edgeKeys.end());
    std::sort(faceKeys.begin(), faceKeys.end());
    faceKeys.erase(std::unique(faceKeys.begin(), faceKeys.end()), faceKeys.end());

    std::vector<DecEdge3D> edges(edgeKeys.size());
    std::vector<Entry> d0Entries;
    d0Entries.reserve(edgeKeys.size() * 2);
    for (std::size_t edge = 0; edge < edgeKeys.size(); ++edge)
    {
        edges[edge] = {VertexIndex{edgeKeys[edge][0]}, VertexIndex{edgeKeys[edge][1]}};
        d0Entries.push_back({edge, edgeKeys[edge][0], -1.0});
        d0Entries.push_back({edge, edgeKeys[edge][1], 1.0});
    }

    // ∂[a, b, c] = [b, c] − [a, c] + [a, b]（各辺は昇順なので向きは辺の向きと同じ）。
    std::vector<DecFace3D> faces(faceKeys.size());
    std::vector<Entry> d1Entries;
    d1Entries.reserve(faceKeys.size() * 3);
    for (std::size_t face = 0; face < faceKeys.size(); ++face)
    {
        const FaceKey& key = faceKeys[face];
        faces[face].m_Vertices = {VertexIndex{key[0]}, VertexIndex{key[1]}, VertexIndex{key[2]}};
        d1Entries.push_back({face, FindIndex(edgeKeys, EdgeKey{key[1], key[2]}), 1.0});
        d1Entries.push_back({face, FindIndex(edgeKeys, EdgeKey{key[0], key[2]}), -1.0});
        d1Entries.push_back({face, FindIndex(edgeKeys, EdgeKey{key[0], key[1]}), 1.0});
    }

    // ∂[v0, v1, v2, v3] = Σ_i (−1)^i [v0 … v̂i … v3]。各項を昇順の三角形へ並べ替えた置換の符号を掛けます。
    // 三角形を含むセルの数を数え、1 つなら境界とします。
    std::vector<std::uint32_t> faceCellCounts(faceKeys.size(), 0);
    std::vector<Entry> d2Entries;
    d2Entries.reserve(cellCount * 4);
    for (std::size_t cell = 0; cell < cellCount; ++cell)
    {
        const TetVertices& vertices = mesh.m_Cells[cell];
        for (std::size_t omitted = 0; omitted < 4; ++omitted)
        {
            std::array<std::uint32_t, 3> remaining{};
            std::size_t count = 0;
            for (std::size_t i = 0; i < 4; ++i)
            {
                if (i != omitted)
                {
                    remaining[count] = vertices[i];
                    ++count;
                }
            }
            const SortedFace sorted = SortFace(remaining[0], remaining[1], remaining[2]);
            const double alternating = (omitted % 2 == 0) ? 1.0 : -1.0;
            const std::uint32_t face = FindIndex(faceKeys, sorted.m_Key);
            d2Entries.push_back({cell, face, alternating * static_cast<double>(sorted.m_Sign)});
            ++faceCellCounts[face];
        }
    }
    for (std::size_t face = 0; face < faceKeys.size(); ++face)
    {
        faces[face].m_IsBoundary = faceCellCounts[face] == 1;
    }

    // 同じ (行, 列) は現れないため（辺・三角形はそれぞれ異なる頂点の組）、FromCOO の重複加算で ±1 が打ち消し合うことはありません。
    auto d0 = math::SparseMatrix<double>::FromCOO(edgeKeys.size(), vertexCount, d0Entries);
    auto d1 = math::SparseMatrix<double>::FromCOO(faceKeys.size(), edgeKeys.size(), d1Entries);
    auto d2 = math::SparseMatrix<double>::FromCOO(cellCount, faceKeys.size(), d2Entries);
    if (d0.has_value() == false || d1.has_value() == false || d2.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    return DecComplex3D(vertexCount, mesh.m_Cells, std::move(edges), std::move(faces), std::move(*d0), std::move(*d1), std::move(*d2));
}

DecComplex3D::DecComplex3D(std::uint32_t vertexCount, std::vector<TetVertices> cells, std::vector<DecEdge3D> edges,
                           std::vector<DecFace3D> faces, math::SparseMatrix<double> d0, math::SparseMatrix<double> d1,
                           math::SparseMatrix<double> d2)
    : m_VertexCount(vertexCount)
    , m_Cells(std::move(cells))
    , m_Edges(std::move(edges))
    , m_Faces(std::move(faces))
    , m_D0(std::move(d0))
    , m_D1(std::move(d1))
    , m_D2(std::move(d2))
{
}

std::uint32_t DecComplex3D::GetVertexCount() const
{
    return m_VertexCount;
}

std::uint32_t DecComplex3D::GetEdgeCount() const
{
    return static_cast<std::uint32_t>(m_Edges.size());
}

std::uint32_t DecComplex3D::GetFaceCount() const
{
    return static_cast<std::uint32_t>(m_Faces.size());
}

std::uint32_t DecComplex3D::GetCellCount() const
{
    return static_cast<std::uint32_t>(m_Cells.size());
}

const DecEdge3D& DecComplex3D::GetEdge(EdgeIndex edge) const
{
    return m_Edges[edge.m_Value];
}

const DecFace3D& DecComplex3D::GetFace(FaceIndex face) const
{
    return m_Faces[face.m_Value];
}

const TetVertices& DecComplex3D::GetCell(std::uint32_t cell) const
{
    return m_Cells[cell];
}

std::optional<EdgeIndex> DecComplex3D::FindEdge(VertexIndex first, VertexIndex second) const
{
    const EdgeKey key = MakeEdgeKey(first.m_Value, second.m_Value);
    // m_Edges は (origin, target) の辞書順に並んでいます（Build の番号付け）。
    const auto found = std::lower_bound(m_Edges.begin(), m_Edges.end(), key, [](const DecEdge3D& edge, const EdgeKey& value)
                                        { return EdgeKey{edge.m_Origin.m_Value, edge.m_Target.m_Value} < value; });
    if (found == m_Edges.end() || found->m_Origin.m_Value != key[0] || found->m_Target.m_Value != key[1])
    {
        return std::nullopt;
    }
    return EdgeIndex{static_cast<std::uint32_t>(found - m_Edges.begin())};
}

std::optional<FaceIndex> DecComplex3D::FindFace(VertexIndex first, VertexIndex second, VertexIndex third) const
{
    const FaceKey key = SortFace(first.m_Value, second.m_Value, third.m_Value).m_Key;
    auto toKey = [](const DecFace3D& face)
    { return FaceKey{face.m_Vertices[0].m_Value, face.m_Vertices[1].m_Value, face.m_Vertices[2].m_Value}; };
    const auto found = std::lower_bound(m_Faces.begin(), m_Faces.end(), key,
                                        [&](const DecFace3D& face, const FaceKey& value) { return toKey(face) < value; });
    if (found == m_Faces.end() || toKey(*found) != key)
    {
        return std::nullopt;
    }
    return FaceIndex{static_cast<std::uint32_t>(found - m_Faces.begin())};
}

const math::SparseMatrix<double>& DecComplex3D::GetD0() const
{
    return m_D0;
}

const math::SparseMatrix<double>& DecComplex3D::GetD1() const
{
    return m_D1;
}

const math::SparseMatrix<double>& DecComplex3D::GetD2() const
{
    return m_D2;
}
}
