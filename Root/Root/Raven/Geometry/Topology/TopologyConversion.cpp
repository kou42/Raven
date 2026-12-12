#include "Raven/Geometry/Topology/TopologyConversion.h"
#include <algorithm>

namespace Raven::geometry
{
GeometryResult<QuadEdgeConversion> ConvertToQuadEdge(const HalfEdgeMesh& mesh)
{
    QuadEdgeConversion result;
    const std::uint32_t halfEdgeCount = mesh.GetHalfEdgeCount();
    result.m_HalfEdgeToQuadEdge.assign(halfEdgeCount, QuadEdgeRef{});

    for (std::uint32_t h = 0; h < halfEdgeCount; ++h)
    {
        const HalfEdgeIndex twin = mesh.GetTwin(HalfEdgeIndex{h});
        if (twin.m_Value < h)
        {
            continue;
        }
        const auto created = result.m_Mesh.MakeEdge();
        if (created.HasValue() == false)
        {
            return MakeGeometryError(created.GetError());
        }
        result.m_HalfEdgeToQuadEdge[h] = *created;
        result.m_HalfEdgeToQuadEdge[twin.m_Value] = created->Sym();
    }

    QuadEdgeMesh& quad = result.m_Mesh;
    const auto& q = result.m_HalfEdgeToQuadEdge;
    for (std::uint32_t h = 0; h < halfEdgeCount; ++h)
    {
        const HalfEdgeIndex halfEdge{h};
        const QuadEdgeRef e = q[h];
        // 主辺の輪: Onext(q(h)) = q(twin(prev(h)))（始点の周りを反時計回り）。
        quad.NextRef(e) = q[mesh.RotateAroundOrigin(halfEdge).m_Value];
        // 双対辺の輪は恒等式 Onext(Rot(e)) = InvRot(Oprev(e)) から求めます。
        // Oprev(q(h)) は Onext の逆なので q(x)（twin(prev(x)) = h、すなわち x = next(twin(h))）です。
        quad.NextRef(e.Rot()) = q[mesh.GetNext(mesh.GetTwin(halfEdge)).m_Value].InvRot();
        quad.SetData(e, mesh.GetOrigin(halfEdge).m_Value);
        quad.SetData(e.InvRot(), mesh.GetFace(halfEdge).m_Value);
    }
    return result;
}

GeometryResult<HalfEdgeMesh> ConvertToHalfEdge(const QuadEdgeMesh& mesh, std::uint32_t vertexCount)
{
    const std::vector<QuadEdgeRef> edges = mesh.GetLiveEdges();
    // 主辺（両向き）を番号順に並べ、各 Lnext の輪を最小番号の辺から 1 回だけ辿ります。
    std::vector<QuadEdgeRef> primal;
    primal.reserve(edges.size() * 2);
    for (const QuadEdgeRef e : edges)
    {
        if (mesh.GetOrigin(e).m_Value >= vertexCount || mesh.GetDestination(e).m_Value >= vertexCount)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, e.GetRecord());
        }
        primal.push_back(e);
        primal.push_back(e.Sym());
    }

    struct FaceLoop
    {
        std::uint32_t m_Face;
        std::vector<std::uint32_t> m_Vertices;
    };
    std::vector<FaceLoop> loops;
    std::vector<bool> isVisited(static_cast<std::size_t>(mesh.GetRecordCount()) * 4, false);
    for (const QuadEdgeRef start : primal)
    {
        if (isVisited[start.m_Value] == true)
        {
            continue;
        }
        std::vector<std::uint32_t> vertices;
        QuadEdgeRef current = start;
        do
        {
            isVisited[current.m_Value] = true;
            vertices.push_back(mesh.GetOrigin(current).m_Value);
            current = mesh.Lnext(current);
            // Lnext は置換なので輪は必ず閉じますが、生存していない辺へ出た場合は構造の破損として扱います。
            if (mesh.IsAlive(current) == false || vertices.size() > primal.size())
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, start.GetRecord());
            }
        } while (current != start);
        const FaceIndex face = mesh.GetLeft(start);
        if (face.IsValid() == true)
        {
            loops.push_back(FaceLoop{face.m_Value, std::move(vertices)});
        }
    }

    // 面番号ごとに並べ、0 〜 面数-1 がちょうど一度ずつ現れることを確認します。
    std::stable_sort(loops.begin(), loops.end(), [](const FaceLoop& a, const FaceLoop& b)
    {
        return a.m_Face < b.m_Face;
    });
    PolygonList polygons;
    for (std::uint32_t f = 0; f < loops.size(); ++f)
    {
        if (loops[f].m_Face != f)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, loops[f].m_Face);
        }
        polygons.AddFace(loops[f].m_Vertices);
    }
    return HalfEdgeMesh::Build(vertexCount, polygons);
}
}
