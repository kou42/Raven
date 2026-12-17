#include "Raven/Geometry/DEC/DecComplex.h"
#include <utility>

namespace Raven::geometry
{
GeometryResult<DecComplex2D> DecComplex2D::Build(const HalfEdgeMesh& mesh)
{
    using Entry = math::SparseMatrix<double>::Entry;
    const std::uint32_t vertexCount = mesh.GetVertexCount();
    const std::uint32_t halfEdgeCount = mesh.GetHalfEdgeCount();
    const std::uint32_t faceCount = mesh.GetFaceCount();
    if (faceCount == 0)
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }

    // 半辺の番号の昇順に走査し、twin より小さい半辺（代表）に出会った順に辺番号を振ります。
    // twin 側は代表を処理した時点で −1 の向きとして登録するので、走査は 1 回で済みます。
    std::vector<DecEdge> edges;
    edges.reserve(mesh.GetEdgeCount());
    std::vector<DecOrientedEdge> halfEdgeEdges(halfEdgeCount);
    for (std::uint32_t index = 0; index < halfEdgeCount; ++index)
    {
        const HalfEdgeIndex halfEdge{index};
        const HalfEdgeIndex twin = mesh.GetTwin(halfEdge);
        if (twin < halfEdge)
        {
            continue;
        }
        const EdgeIndex edge{static_cast<std::uint32_t>(edges.size())};
        edges.push_back({mesh.GetOrigin(halfEdge), mesh.GetTarget(halfEdge), halfEdge, mesh.IsBoundary(twin)});
        halfEdgeEdges[index] = {edge, 1};
        halfEdgeEdges[twin.m_Value] = {edge, -1};
    }

    std::vector<Entry> d0Entries;
    d0Entries.reserve(edges.size() * 2);
    for (std::size_t edge = 0; edge < edges.size(); ++edge)
    {
        d0Entries.push_back({edge, edges[edge].m_Origin.m_Value, -1.0});
        d0Entries.push_back({edge, edges[edge].m_Target.m_Value, 1.0});
    }

    // 面の周回は代表半辺から next でたどります。HalfEdgeMesh が多様体を保証するため、同じ面に同じ辺が 2 回現れることはなく、
    // FromCOO の重複加算で ±1 が打ち消し合うことはありません。
    std::vector<Entry> d1Entries;
    d1Entries.reserve(halfEdgeCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        const HalfEdgeIndex start = mesh.GetFaceHalfEdge(FaceIndex{face});
        HalfEdgeIndex current = start;
        do
        {
            const DecOrientedEdge& oriented = halfEdgeEdges[current.m_Value];
            d1Entries.push_back({face, oriented.m_Edge.m_Value, static_cast<double>(oriented.m_Sign)});
            current = mesh.GetNext(current);
        }
        while (current != start);
    }

    auto d0 = math::SparseMatrix<double>::FromCOO(edges.size(), vertexCount, d0Entries);
    auto d1 = math::SparseMatrix<double>::FromCOO(faceCount, edges.size(), d1Entries);
    if (d0.has_value() == false || d1.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    return DecComplex2D(vertexCount, faceCount, std::move(edges), std::move(halfEdgeEdges), std::move(*d0), std::move(*d1));
}

DecComplex2D::DecComplex2D(std::uint32_t vertexCount, std::uint32_t faceCount, std::vector<DecEdge> edges,
                           std::vector<DecOrientedEdge> halfEdgeEdges, math::SparseMatrix<double> d0, math::SparseMatrix<double> d1)
    : m_VertexCount(vertexCount)
    , m_FaceCount(faceCount)
    , m_Edges(std::move(edges))
    , m_HalfEdgeEdges(std::move(halfEdgeEdges))
    , m_D0(std::move(d0))
    , m_D1(std::move(d1))
{
}

std::uint32_t DecComplex2D::GetVertexCount() const
{
    return m_VertexCount;
}

std::uint32_t DecComplex2D::GetEdgeCount() const
{
    return static_cast<std::uint32_t>(m_Edges.size());
}

std::uint32_t DecComplex2D::GetFaceCount() const
{
    return m_FaceCount;
}

const DecEdge& DecComplex2D::GetEdge(EdgeIndex edge) const
{
    return m_Edges[edge.m_Value];
}

DecOrientedEdge DecComplex2D::GetHalfEdgeEdge(HalfEdgeIndex halfEdge) const
{
    return m_HalfEdgeEdges[halfEdge.m_Value];
}

const math::SparseMatrix<double>& DecComplex2D::GetD0() const
{
    return m_D0;
}

const math::SparseMatrix<double>& DecComplex2D::GetD1() const
{
    return m_D1;
}
}
