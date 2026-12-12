#include "Raven/Geometry/Topology/TopologyValidation.h"
#include <algorithm>
#include <numeric>

namespace Raven::geometry
{
namespace
{
// 素集合森（経路半減 + サイズ併合）です。根の選び方は併合順だけで決まるため、結果は決定的です。
class DisjointSet
{
public:
    explicit DisjointSet(std::size_t count) : m_Parent(count), m_Size(count, 1)
    {
        std::iota(m_Parent.begin(), m_Parent.end(), 0u);
    }

    std::uint32_t Find(std::uint32_t element)
    {
        while (m_Parent[element] != element)
        {
            m_Parent[element] = m_Parent[m_Parent[element]];
            element = m_Parent[element];
        }
        return element;
    }

    void Unite(std::uint32_t a, std::uint32_t b)
    {
        a = Find(a);
        b = Find(b);
        if (a == b)
        {
            return;
        }
        if (m_Size[a] < m_Size[b])
        {
            std::swap(a, b);
        }
        m_Parent[b] = a;
        m_Size[a] += m_Size[b];
    }

private:
    std::vector<std::uint32_t> m_Parent;
    std::vector<std::uint32_t> m_Size;
};

// 面の 1 辺の使用です。m_CornerLow / m_CornerHigh は、その辺の低い番号・高い番号の頂点に当たる m_Indices 上の位置（角）です。
struct EdgeUse
{
    std::uint32_t m_Low;
    std::uint32_t m_High;
    std::uint32_t m_Face;
    std::uint32_t m_CornerLow;
    std::uint32_t m_CornerHigh;
    // 面の頂点順で低い番号 → 高い番号の向きに使っていれば true です。
    bool m_IsForward;
};

// 内部辺（2 面が共有）で隣接する面の関係です。m_IsSameDirection は 2 面が辺を同じ向きに使っていることを表します。
struct FaceAdjacency
{
    std::uint32_t m_Neighbor;
    bool m_IsSameDirection;
};
}

GeometryResult<TopologyReport> AnalyzeTopology(std::uint32_t vertexCount, const PolygonList& polygons)
{
    const auto validation = ValidatePolygonList(polygons, vertexCount);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }

    TopologyReport report;
    const std::uint32_t faceCount = polygons.GetFaceCount();
    const std::uint32_t cornerCount = static_cast<std::uint32_t>(polygons.m_Indices.size());
    report.m_FaceCount = faceCount;
    report.m_IsolatedVertexCount = vertexCount;
    if (faceCount == 0)
    {
        return report;
    }

    std::vector<EdgeUse> uses;
    uses.reserve(cornerCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        const std::uint32_t begin = polygons.m_FaceStarts[face];
        const std::uint32_t end = polygons.m_FaceStarts[face + 1];
        for (std::uint32_t corner = begin; corner < end; ++corner)
        {
            const std::uint32_t nextCorner = corner + 1 == end ? begin : corner + 1;
            const std::uint32_t a = polygons.m_Indices[corner];
            const std::uint32_t b = polygons.m_Indices[nextCorner];
            if (a < b)
            {
                uses.push_back(EdgeUse{a, b, face, corner, nextCorner, true});
            }
            else
            {
                uses.push_back(EdgeUse{b, a, face, nextCorner, corner, false});
            }
        }
    }
    std::sort(uses.begin(), uses.end(), [](const EdgeUse& x, const EdgeUse& y)
    {
        if (x.m_Low != y.m_Low)
        {
            return x.m_Low < y.m_Low;
        }
        if (x.m_High != y.m_High)
        {
            return x.m_High < y.m_High;
        }
        if (x.m_Face != y.m_Face)
        {
            return x.m_Face < y.m_Face;
        }
        return x.m_CornerLow < y.m_CornerLow;
    });

    // 面の連結成分（頂点の共有でつなぐ）です。
    DisjointSet faceSets(faceCount);
    std::vector<std::uint32_t> firstFaceOfVertex(vertexCount, FaceIndex::InvalidValue);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        for (const std::uint32_t vertex : polygons.GetFace(face))
        {
            if (firstFaceOfVertex[vertex] == FaceIndex::InvalidValue)
            {
                firstFaceOfVertex[vertex] = face;
            }
            else
            {
                faceSets.Unite(firstFaceOfVertex[vertex], face);
            }
        }
    }
    report.m_FaceComponent.resize(faceCount);
    std::vector<std::uint32_t> componentOfRoot(faceCount, FaceIndex::InvalidValue);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        const std::uint32_t root = faceSets.Find(face);
        if (componentOfRoot[root] == FaceIndex::InvalidValue)
        {
            componentOfRoot[root] = static_cast<std::uint32_t>(report.m_Components.size());
            report.m_Components.emplace_back();
        }
        report.m_FaceComponent[face] = componentOfRoot[root];
        ++report.m_Components[componentOfRoot[root]].m_FaceCount;
    }
    std::vector<std::uint32_t> componentOfVertex(vertexCount, FaceIndex::InvalidValue);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (firstFaceOfVertex[vertex] != FaceIndex::InvalidValue)
        {
            componentOfVertex[vertex] = report.m_FaceComponent[firstFaceOfVertex[vertex]];
            ++report.m_Components[componentOfVertex[vertex]].m_VertexCount;
            ++report.m_VertexCount;
        }
    }
    report.m_IsolatedVertexCount = vertexCount - report.m_VertexCount;

    // 辺ごとの分類と、頂点周りの角の併合、境界辺グラフの構築を 1 回の走査で行います。
    DisjointSet cornerSets(cornerCount);
    DisjointSet boundarySets(vertexCount);
    std::vector<bool> isOnBoundary(vertexCount, false);
    std::vector<bool> isNonManifoldVertex(vertexCount, false);
    std::vector<std::vector<FaceAdjacency>> adjacency(faceCount);
    std::vector<bool> isComponentEdgeManifold(report.m_Components.size(), true);
    for (std::size_t groupBegin = 0; groupBegin < uses.size();)
    {
        std::size_t groupEnd = groupBegin + 1;
        while (groupEnd < uses.size() && uses[groupEnd].m_Low == uses[groupBegin].m_Low && uses[groupEnd].m_High == uses[groupBegin].m_High)
        {
            ++groupEnd;
        }
        const EdgeUse& first = uses[groupBegin];
        const VertexPair edge{first.m_Low, first.m_High};
        const std::size_t useCount = groupEnd - groupBegin;
        const std::uint32_t component = componentOfVertex[first.m_Low];
        TopologyComponent& info = report.m_Components[component];
        ++report.m_EdgeCount;
        ++info.m_EdgeCount;
        for (std::size_t i = groupBegin + 1; i < groupEnd; ++i)
        {
            cornerSets.Unite(first.m_CornerLow, uses[i].m_CornerLow);
            cornerSets.Unite(first.m_CornerHigh, uses[i].m_CornerHigh);
        }
        if (useCount == 1)
        {
            ++report.m_BoundaryEdgeCount;
            ++info.m_BoundaryEdgeCount;
            boundarySets.Unite(first.m_Low, first.m_High);
            isOnBoundary[first.m_Low] = true;
            isOnBoundary[first.m_High] = true;
        }
        else if (useCount == 2)
        {
            const EdgeUse& second = uses[groupBegin + 1];
            const bool isSameDirection = first.m_IsForward == second.m_IsForward;
            if (isSameDirection == true)
            {
                report.m_InconsistentEdges.push_back(edge);
                info.m_IsConsistentlyOriented = false;
            }
            adjacency[first.m_Face].push_back(FaceAdjacency{second.m_Face, isSameDirection});
            adjacency[second.m_Face].push_back(FaceAdjacency{first.m_Face, isSameDirection});
        }
        else
        {
            report.m_NonManifoldEdges.push_back(edge);
            isNonManifoldVertex[first.m_Low] = true;
            isNonManifoldVertex[first.m_High] = true;
            isComponentEdgeManifold[component] = false;
        }
        groupBegin = groupEnd;
    }

    // 頂点周りの扇の数: 同じ頂点の角が複数の集合に分かれていれば非多様体頂点です。
    constexpr std::uint32_t noRoot = VertexIndex::InvalidValue;
    std::vector<std::uint32_t> fanRoot(vertexCount, noRoot);
    for (std::uint32_t corner = 0; corner < cornerCount; ++corner)
    {
        const std::uint32_t vertex = polygons.m_Indices[corner];
        const std::uint32_t root = cornerSets.Find(corner);
        if (fanRoot[vertex] == noRoot)
        {
            fanRoot[vertex] = root;
        }
        else if (fanRoot[vertex] != root)
        {
            isNonManifoldVertex[vertex] = true;
        }
    }
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (isNonManifoldVertex[vertex] == true)
        {
            report.m_NonManifoldVertices.push_back(VertexIndex{vertex});
            report.m_Components[componentOfVertex[vertex]].m_IsManifold = false;
        }
    }

    // 境界ループ数: 境界辺グラフの連結成分（境界上の頂点の根の種類）を成分ごとに数えます。
    std::vector<bool> isRootCounted(vertexCount, false);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (isOnBoundary[vertex] == false)
        {
            continue;
        }
        const std::uint32_t root = boundarySets.Find(vertex);
        if (isRootCounted[root] == false)
        {
            isRootCounted[root] = true;
            ++report.m_BoundaryLoopCount;
            ++report.m_Components[componentOfVertex[vertex]].m_BoundaryLoopCount;
        }
    }

    // 向き付け可能性: 辺多様体の成分で、面に反転フラグを幅優先で割り当て、矛盾がないか調べます。
    // 共有辺を同じ向きに使う 2 面はフラグが異なり、逆向きに使う 2 面はフラグが等しくなければなりません。
    constexpr std::uint8_t unassigned = 2;
    std::vector<std::uint8_t> flip(faceCount, unassigned);
    std::vector<std::uint32_t> queue;
    for (std::uint32_t seed = 0; seed < faceCount; ++seed)
    {
        const std::uint32_t component = report.m_FaceComponent[seed];
        if (flip[seed] != unassigned)
        {
            continue;
        }
        if (isComponentEdgeManifold[component] == false)
        {
            report.m_Components[component].m_IsOrientable = false;
            report.m_Components[component].m_IsManifold = false;
            continue;
        }
        flip[seed] = 0;
        queue.assign(1, seed);
        for (std::size_t head = 0; head < queue.size(); ++head)
        {
            const std::uint32_t face = queue[head];
            for (const FaceAdjacency& neighbor : adjacency[face])
            {
                const std::uint8_t required = neighbor.m_IsSameDirection == true ? static_cast<std::uint8_t>(1 - flip[face]) : flip[face];
                if (flip[neighbor.m_Neighbor] == unassigned)
                {
                    flip[neighbor.m_Neighbor] = required;
                    queue.push_back(neighbor.m_Neighbor);
                }
                else if (flip[neighbor.m_Neighbor] != required)
                {
                    report.m_Components[component].m_IsOrientable = false;
                }
            }
        }
    }

    for (TopologyComponent& component : report.m_Components)
    {
        component.m_EulerCharacteristic = static_cast<std::int64_t>(component.m_VertexCount) - static_cast<std::int64_t>(component.m_EdgeCount) + static_cast<std::int64_t>(component.m_FaceCount);
        report.m_IsManifold = report.m_IsManifold && component.m_IsManifold;
        report.m_IsConsistentlyOriented = report.m_IsConsistentlyOriented && component.m_IsConsistentlyOriented;
        report.m_IsOrientable = report.m_IsOrientable && component.m_IsOrientable;
    }
    report.m_EulerCharacteristic = static_cast<std::int64_t>(report.m_VertexCount) - static_cast<std::int64_t>(report.m_EdgeCount) + static_cast<std::int64_t>(report.m_FaceCount);
    report.m_IsClosed = report.m_BoundaryEdgeCount == 0;

    if (report.m_IsManifold == false)
    {
        report.m_Class = SurfaceClass::NonManifold;
    }
    else if (report.m_IsConsistentlyOriented == false)
    {
        report.m_Class = SurfaceClass::InconsistentlyOriented;
    }
    else if (report.m_IsClosed == true)
    {
        report.m_Class = SurfaceClass::ClosedManifold;
    }
    else
    {
        report.m_Class = SurfaceClass::ManifoldWithBoundary;
    }
    return report;
}
}
