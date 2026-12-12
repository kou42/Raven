#include "Raven/Geometry/Delaunay/TriangleConnectivity2D.h"
#include <algorithm>
#include <limits>

namespace Raven::geometry
{
namespace
{
constexpr int NextIndex(int i)
{
    return (i + 1) % 3;
}

constexpr int PreviousIndex(int i)
{
    return (i + 2) % 3;
}

// 三角形の生成上限です。TriangleIndex の無効値と衝突しないよう、InvalidValue 未満に制限します。
constexpr std::uint32_t MaxTriangleCount = TriangleIndex::InvalidValue - 1u;

// 向き付き辺 (origin, destination) と、それを持つ三角形の位置の組です（Build と変換での辺の照合に使います）。
struct DirectedEdgeEntry
{
    std::uint32_t m_Origin = 0;
    std::uint32_t m_Destination = 0;
    std::uint32_t m_Triangle = 0;
    int m_Edge = 0;
};

bool LessByEndpoints(const DirectedEdgeEntry& lhs, const DirectedEdgeEntry& rhs)
{
    if (lhs.m_Origin != rhs.m_Origin)
    {
        return lhs.m_Origin < rhs.m_Origin;
    }
    return lhs.m_Destination < rhs.m_Destination;
}

// 端点で整列済みの列から (origin, destination) を二分探索します。なければ nullptr です。
const DirectedEdgeEntry* FindDirectedEdge(const std::vector<DirectedEdgeEntry>& sortedEdges, std::uint32_t origin, std::uint32_t destination)
{
    DirectedEdgeEntry key;
    key.m_Origin = origin;
    key.m_Destination = destination;
    const auto it = std::lower_bound(sortedEdges.begin(), sortedEdges.end(), key, LessByEndpoints);
    if (it == sortedEdges.end() || it->m_Origin != origin || it->m_Destination != destination)
    {
        return nullptr;
    }
    return &*it;
}
}

GeometryResult<TriangleIndex> TriangleConnectivity2D::CreateTriangle(VertexIndex a, VertexIndex b, VertexIndex c)
{
    if (a.IsValid() == false || b.IsValid() == false || c.IsValid() == false)
    {
        return MakeGeometryError(GeometryStatus::IndexOutOfRange);
    }
    if (a == b || b == c || c == a)
    {
        return MakeGeometryError(GeometryStatus::DegenerateElement);
    }
    std::uint32_t slot = 0;
    if (m_FreeTriangles.empty() == false)
    {
        slot = m_FreeTriangles.back();
        m_FreeTriangles.pop_back();
    }
    else
    {
        if (m_Triangles.size() >= MaxTriangleCount)
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded);
        }
        slot = static_cast<std::uint32_t>(m_Triangles.size());
        m_Triangles.emplace_back();
    }
    Triangle& triangle = m_Triangles[slot];
    triangle.m_Vertices = {a, b, c};
    triangle.m_Neighbors = {TriangleIndex::Invalid(), TriangleIndex::Invalid(), TriangleIndex::Invalid()};
    triangle.m_IsAlive = true;
    ++m_LiveTriangleCount;
    if (a != InfiniteVertex && b != InfiniteVertex && c != InfiniteVertex)
    {
        ++m_LiveRealTriangleCount;
    }
    return TriangleIndex{slot};
}

GeometryResult<void> TriangleConnectivity2D::DestroyTriangle(TriangleIndex t)
{
    if (IsAlive(t) == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidHandle, t.m_Value);
    }
    if (IsGhost(t) == false)
    {
        --m_LiveRealTriangleCount;
    }
    Triangle& triangle = m_Triangles[t.m_Value];
    triangle.m_IsAlive = false;
    triangle.m_Neighbors = {TriangleIndex::Invalid(), TriangleIndex::Invalid(), TriangleIndex::Invalid()};
    --m_LiveTriangleCount;
    m_FreeTriangles.push_back(t.m_Value);
    return {};
}

void TriangleConnectivity2D::SetNeighbor(TriangleIndex t, int i, TriangleIndex n)
{
    if (IsAlive(t) == false || i < 0 || i > 2)
    {
        return;
    }
    m_Triangles[t.m_Value].m_Neighbors[static_cast<std::size_t>(i)] = n;
}

bool TriangleConnectivity2D::IsAlive(TriangleIndex t) const
{
    return t.IsValid() == true && t.m_Value < m_Triangles.size() && m_Triangles[t.m_Value].m_IsAlive == true;
}

bool TriangleConnectivity2D::IsGhost(TriangleIndex t) const
{
    const Triangle& triangle = m_Triangles[t.m_Value];
    return triangle.m_Vertices[0] == InfiniteVertex || triangle.m_Vertices[1] == InfiniteVertex || triangle.m_Vertices[2] == InfiniteVertex;
}

VertexIndex TriangleConnectivity2D::GetVertex(TriangleIndex t, int i) const
{
    return m_Triangles[t.m_Value].m_Vertices[static_cast<std::size_t>(i)];
}

TriangleIndex TriangleConnectivity2D::GetNeighbor(TriangleIndex t, int i) const
{
    return m_Triangles[t.m_Value].m_Neighbors[static_cast<std::size_t>(i)];
}

int TriangleConnectivity2D::FindVertex(TriangleIndex t, VertexIndex v) const
{
    const Triangle& triangle = m_Triangles[t.m_Value];
    for (int i = 0; i < 3; ++i)
    {
        if (triangle.m_Vertices[static_cast<std::size_t>(i)] == v)
        {
            return i;
        }
    }
    return -1;
}

int TriangleConnectivity2D::FindNeighbor(TriangleIndex t, TriangleIndex n) const
{
    const Triangle& triangle = m_Triangles[t.m_Value];
    for (int i = 0; i < 3; ++i)
    {
        if (triangle.m_Neighbors[static_cast<std::size_t>(i)] == n)
        {
            return i;
        }
    }
    return -1;
}

TriangleIndex TriangleConnectivity2D::GetVertexTriangle(VertexIndex v) const
{
    if (v == InfiniteVertex)
    {
        return m_InfiniteVertexTriangle;
    }
    if (v.IsValid() == false || v.m_Value >= m_VertexTriangles.size())
    {
        return TriangleIndex::Invalid();
    }
    return m_VertexTriangles[v.m_Value];
}

void TriangleConnectivity2D::SetVertexTriangle(VertexIndex v, TriangleIndex t)
{
    if (v == InfiniteVertex)
    {
        m_InfiniteVertexTriangle = t;
        return;
    }
    if (v.IsValid() == false)
    {
        return;
    }
    if (v.m_Value >= m_VertexTriangles.size())
    {
        m_VertexTriangles.resize(static_cast<std::size_t>(v.m_Value) + 1u);
    }
    m_VertexTriangles[v.m_Value] = t;
}

GeometryResult<std::vector<TriangleIndex>> TriangleConnectivity2D::CollectVertexStar(VertexIndex v) const
{
    const TriangleIndex start = GetVertexTriangle(v);
    if (IsAlive(start) == false || FindVertex(start, v) < 0)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity, v.m_Value);
    }
    std::vector<TriangleIndex> star;
    TriangleIndex current = start;
    // 閉じた構造では星の三角形数は生存三角形数以下です。上限を超えたら巡回が閉じていません。
    const std::uint32_t limit = m_LiveTriangleCount + 1u;
    do
    {
        star.push_back(current);
        if (star.size() > limit)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, v.m_Value);
        }
        const int k = FindVertex(current, v);
        // current = (v, a, b) のとき、反時計回りの次の三角形は辺 v→b を共有する三角形、つまり a の対辺の隣接です。
        const TriangleIndex next = GetNeighbor(current, NextIndex(k));
        if (IsAlive(next) == false || FindVertex(next, v) < 0)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, v.m_Value);
        }
        current = next;
    } while (current != start);
    return star;
}

GeometryResult<std::vector<TriangleIndex>> TriangleConnectivity2D::ReplaceCavity(std::span<const TriangleIndex> cavity, VertexIndex v)
{
    if (cavity.empty() == true || v.IsValid() == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    // 印の世代を進めます。周回したら全印を消して 1 から数え直します。
    ++m_MarkStamp;
    if (m_MarkStamp == 0)
    {
        std::fill(m_Marks.begin(), m_Marks.end(), 0u);
        m_MarkStamp = 1;
    }
    if (m_Marks.size() < m_Triangles.size())
    {
        m_Marks.resize(m_Triangles.size(), 0u);
    }
    for (const TriangleIndex t : cavity)
    {
        if (IsAlive(t) == false || m_Marks[t.m_Value] == m_MarkStamp)
        {
            return MakeGeometryError(GeometryStatus::InvalidHandle, t.m_Value);
        }
        m_Marks[t.m_Value] = m_MarkStamp;
    }

    // 境界辺: キャビティの三角形の辺のうち、隣接がキャビティ外のものです。三角形内の反時計回りの向き (a, b) で集めます。
    struct BoundaryEdge
    {
        VertexIndex m_Origin;
        VertexIndex m_Destination;
        TriangleIndex m_Outside;
        int m_OutsideEdge = -1;
    };
    std::vector<BoundaryEdge> boundary;
    boundary.reserve(cavity.size() + 2u);
    for (const TriangleIndex t : cavity)
    {
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = GetNeighbor(t, i);
            if (IsAlive(n) == false)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, t.m_Value);
            }
            if (m_Marks[n.m_Value] == m_MarkStamp)
            {
                continue;
            }
            BoundaryEdge edge;
            edge.m_Origin = GetVertex(t, NextIndex(i));
            edge.m_Destination = GetVertex(t, PreviousIndex(i));
            edge.m_Outside = n;
            edge.m_OutsideEdge = FindNeighbor(n, t);
            if (edge.m_OutsideEdge < 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, n.m_Value);
            }
            if (edge.m_Origin == v || edge.m_Destination == v)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, t.m_Value);
            }
            boundary.push_back(edge);
        }
    }
    if (boundary.size() < 3u)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }

    // 境界を始点で整列し、始点の重複がないこと（1 本の単純閉路であること）を確かめてから、閉路の順に並べ直します。
    std::sort(boundary.begin(), boundary.end(), [](const BoundaryEdge& lhs, const BoundaryEdge& rhs)
    {
        return lhs.m_Origin < rhs.m_Origin;
    });
    for (std::size_t i = 1; i < boundary.size(); ++i)
    {
        if (boundary[i - 1u].m_Origin == boundary[i].m_Origin)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, boundary[i].m_Origin.m_Value);
        }
    }
    const auto findByOrigin = [&boundary](VertexIndex origin) -> std::size_t
    {
        const auto it = std::lower_bound(boundary.begin(), boundary.end(), origin, [](const BoundaryEdge& edge, VertexIndex key)
        {
            return edge.m_Origin < key;
        });
        if (it == boundary.end() || it->m_Origin != origin)
        {
            return boundary.size();
        }
        return static_cast<std::size_t>(it - boundary.begin());
    };
    std::vector<std::size_t> loop;
    loop.reserve(boundary.size());
    std::size_t current = 0;
    for (std::size_t step = 0; step < boundary.size(); ++step)
    {
        loop.push_back(current);
        current = findByOrigin(boundary[current].m_Destination);
        if (current == boundary.size())
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument);
        }
        if (current == 0 && step + 1u < boundary.size())
        {
            // 全辺を回る前に始点へ戻りました（境界が複数の閉路）。
            return MakeGeometryError(GeometryStatus::InvalidArgument);
        }
    }
    if (current != 0)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    const std::size_t newCount = boundary.size();
    const std::size_t extraSlots = newCount > cavity.size() ? newCount - cavity.size() : 0u;
    if (m_FreeTriangles.size() + (MaxTriangleCount - std::min<std::size_t>(m_Triangles.size(), MaxTriangleCount)) < extraSlots)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }

    // ここから変更します。以降は失敗しません（容量は上で確認済み）。
    for (const TriangleIndex t : cavity)
    {
        (void)DestroyTriangle(t);
    }
    std::vector<TriangleIndex> created(newCount);
    for (std::size_t k = 0; k < newCount; ++k)
    {
        const BoundaryEdge& edge = boundary[loop[k]];
        created[k] = *CreateTriangle(v, edge.m_Origin, edge.m_Destination);
    }
    for (std::size_t k = 0; k < newCount; ++k)
    {
        const BoundaryEdge& edge = boundary[loop[k]];
        const TriangleIndex t = created[k];
        // (v, a, b): 辺 0 = (a, b) は外側、辺 1 = (b, v) は次の新三角形、辺 2 = (v, a) は前の新三角形と共有します。
        SetNeighbor(t, 0, edge.m_Outside);
        SetNeighbor(t, 1, created[(k + 1u) % newCount]);
        SetNeighbor(t, 2, created[(k + newCount - 1u) % newCount]);
        SetNeighbor(edge.m_Outside, edge.m_OutsideEdge, t);
        SetVertexTriangle(edge.m_Origin, t);
    }
    SetVertexTriangle(v, created[0]);
    return created;
}

GeometryResult<void> TriangleConnectivity2D::Flip(TriangleIndex t, int i)
{
    if (IsAlive(t) == false || i < 0 || i > 2)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity, t.m_Value);
    }
    const TriangleIndex n = GetNeighbor(t, i);
    if (IsAlive(n) == false || n == t)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity, t.m_Value);
    }
    const VertexIndex p = GetVertex(t, i);
    const VertexIndex a = GetVertex(t, NextIndex(i));
    const VertexIndex b = GetVertex(t, PreviousIndex(i));
    const int j = FindNeighbor(n, t);
    if (j < 0 || GetVertex(n, NextIndex(j)) != b || GetVertex(n, PreviousIndex(j)) != a)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity, n.m_Value);
    }
    const VertexIndex q = GetVertex(n, j);
    // 外周 4 辺の隣接: (p, a) は t の b の対辺、(b, p) は t の a の対辺、(a, q) は n の b の対辺、(q, b) は n の a の対辺です。
    const TriangleIndex neighborPA = GetNeighbor(t, PreviousIndex(i));
    const TriangleIndex neighborBP = GetNeighbor(t, NextIndex(i));
    // n = (q, b, a) で、b は NextIndex(j)、a は PreviousIndex(j) の位置です。
    const TriangleIndex neighborAQ = GetNeighbor(n, NextIndex(j));
    const TriangleIndex neighborQB = GetNeighbor(n, PreviousIndex(j));

    const bool wasGhostT = IsGhost(t);
    const bool wasGhostN = IsGhost(n);
    Triangle& first = m_Triangles[t.m_Value];
    first.m_Vertices = {p, a, q};
    first.m_Neighbors = {neighborAQ, n, neighborPA};
    Triangle& second = m_Triangles[n.m_Value];
    second.m_Vertices = {p, q, b};
    second.m_Neighbors = {neighborQB, neighborBP, t};
    // 付け替えで実三角形・ゴースト三角形の数が変わる場合（ゴーストを含む flip）に備えて数え直します。
    const bool isGhostT = IsGhost(t);
    const bool isGhostN = IsGhost(n);
    m_LiveRealTriangleCount += static_cast<std::uint32_t>(isGhostT == false) + static_cast<std::uint32_t>(isGhostN == false);
    m_LiveRealTriangleCount -= static_cast<std::uint32_t>(wasGhostT == false) + static_cast<std::uint32_t>(wasGhostN == false);

    if (IsAlive(neighborAQ) == true)
    {
        const int back = FindNeighbor(neighborAQ, n);
        if (back >= 0)
        {
            SetNeighbor(neighborAQ, back, t);
        }
    }
    if (IsAlive(neighborBP) == true)
    {
        const int back = FindNeighbor(neighborBP, t);
        if (back >= 0)
        {
            SetNeighbor(neighborBP, back, n);
        }
    }
    SetVertexTriangle(p, t);
    SetVertexTriangle(a, t);
    SetVertexTriangle(q, t);
    SetVertexTriangle(b, n);
    return {};
}

void TriangleConnectivity2D::ReserveVertices(std::uint32_t count)
{
    if (count > m_VertexTriangles.size())
    {
        m_VertexTriangles.resize(count);
    }
}

void TriangleConnectivity2D::Clear()
{
    m_Triangles.clear();
    m_FreeTriangles.clear();
    m_VertexTriangles.clear();
    m_InfiniteVertexTriangle = TriangleIndex::Invalid();
    m_LiveTriangleCount = 0;
    m_LiveRealTriangleCount = 0;
    m_Marks.clear();
    m_MarkStamp = 0;
}

std::uint32_t TriangleConnectivity2D::GetSlotCount() const
{
    return static_cast<std::uint32_t>(m_Triangles.size());
}

std::uint32_t TriangleConnectivity2D::GetLiveTriangleCount() const
{
    return m_LiveTriangleCount;
}

std::uint32_t TriangleConnectivity2D::GetLiveRealTriangleCount() const
{
    return m_LiveRealTriangleCount;
}

std::vector<TriangleIndex> TriangleConnectivity2D::GetLiveTriangles() const
{
    std::vector<TriangleIndex> result;
    result.reserve(m_LiveTriangleCount);
    for (std::uint32_t i = 0; i < m_Triangles.size(); ++i)
    {
        if (m_Triangles[i].m_IsAlive == true)
        {
            result.push_back(TriangleIndex{i});
        }
    }
    return result;
}

std::uint32_t TriangleConnectivity2D::GetVertexRecordCount() const
{
    return static_cast<std::uint32_t>(m_VertexTriangles.size());
}

GeometryResult<TriangleConnectivity2D> TriangleConnectivity2D::Build(std::uint32_t vertexCount, std::span<const TriangleVertices> triangles)
{
    if (vertexCount >= InfiniteVertex.m_Value)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    // 実三角形 F 個に対してゴーストは高々 F + 2 個です。合計が上限を超えないことを先に確認します。
    if (triangles.size() > (MaxTriangleCount - 2u) / 2u)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    std::vector<DirectedEdgeEntry> edges;
    edges.reserve(triangles.size() * 3u);
    for (std::size_t t = 0; t < triangles.size(); ++t)
    {
        const TriangleVertices& vertices = triangles[t];
        for (int k = 0; k < 3; ++k)
        {
            if (vertices[static_cast<std::size_t>(k)] >= vertexCount)
            {
                return MakeGeometryError(GeometryStatus::IndexOutOfRange, t);
            }
        }
        if (vertices[0] == vertices[1] || vertices[1] == vertices[2] || vertices[2] == vertices[0])
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, t);
        }
        for (int i = 0; i < 3; ++i)
        {
            DirectedEdgeEntry entry;
            entry.m_Origin = vertices[static_cast<std::size_t>(NextIndex(i))];
            entry.m_Destination = vertices[static_cast<std::size_t>(PreviousIndex(i))];
            entry.m_Triangle = static_cast<std::uint32_t>(t);
            entry.m_Edge = i;
            edges.push_back(entry);
        }
    }
    std::sort(edges.begin(), edges.end(), LessByEndpoints);
    for (std::size_t i = 1; i < edges.size(); ++i)
    {
        if (edges[i - 1u].m_Origin == edges[i].m_Origin && edges[i - 1u].m_Destination == edges[i].m_Destination)
        {
            return MakeGeometryError(GeometryStatus::NonManifoldEdge, edges[i].m_Triangle);
        }
    }

    // 境界辺（逆向きの辺がない辺）を数え、各頂点から出る・入る境界辺が高々 1 本であることを確認します。
    std::vector<std::uint32_t> boundaryOut(vertexCount, 0u);
    std::vector<std::uint32_t> boundaryIn(vertexCount, 0u);
    std::vector<std::size_t> boundaryEdges;
    for (std::size_t i = 0; i < edges.size(); ++i)
    {
        if (FindDirectedEdge(edges, edges[i].m_Destination, edges[i].m_Origin) != nullptr)
        {
            continue;
        }
        boundaryEdges.push_back(i);
        if (++boundaryOut[edges[i].m_Origin] > 1u)
        {
            return MakeGeometryError(GeometryStatus::NonManifoldVertex, edges[i].m_Origin);
        }
        if (++boundaryIn[edges[i].m_Destination] > 1u)
        {
            return MakeGeometryError(GeometryStatus::NonManifoldVertex, edges[i].m_Destination);
        }
    }
    for (std::uint32_t v = 0; v < vertexCount; ++v)
    {
        if (boundaryOut[v] != boundaryIn[v])
        {
            return MakeGeometryError(GeometryStatus::NonManifoldVertex, v);
        }
    }

    TriangleConnectivity2D result;
    result.ReserveVertices(vertexCount);
    result.m_Triangles.reserve(triangles.size() + boundaryEdges.size());
    for (const TriangleVertices& vertices : triangles)
    {
        const TriangleIndex t = *result.CreateTriangle(VertexIndex{vertices[0]}, VertexIndex{vertices[1]}, VertexIndex{vertices[2]});
        for (int k = 0; k < 3; ++k)
        {
            result.SetVertexTriangle(VertexIndex{vertices[static_cast<std::size_t>(k)]}, t);
        }
    }
    for (const DirectedEdgeEntry& entry : edges)
    {
        const DirectedEdgeEntry* pTwin = FindDirectedEdge(edges, entry.m_Destination, entry.m_Origin);
        if (pTwin != nullptr)
        {
            result.SetNeighbor(TriangleIndex{entry.m_Triangle}, entry.m_Edge, TriangleIndex{pTwin->m_Triangle});
        }
    }
    // 境界辺 p→q ごとにゴースト (q, p, ∞) を作ります。ゴーストの辺 2 = (q, p) が実三角形と共有する辺です。
    // ghostByFirstVertex[q] は「最初の頂点が q のゴースト」で、各境界頂点にちょうど 1 つあります。
    std::vector<TriangleIndex> ghostByFirstVertex(vertexCount);
    for (const std::size_t index : boundaryEdges)
    {
        const DirectedEdgeEntry& entry = edges[index];
        const TriangleIndex ghost = *result.CreateTriangle(VertexIndex{entry.m_Destination}, VertexIndex{entry.m_Origin}, InfiniteVertex);
        result.SetNeighbor(ghost, 2, TriangleIndex{entry.m_Triangle});
        result.SetNeighbor(TriangleIndex{entry.m_Triangle}, entry.m_Edge, ghost);
        ghostByFirstVertex[entry.m_Destination] = ghost;
        result.SetVertexTriangle(InfiniteVertex, ghost);
    }
    for (const std::size_t index : boundaryEdges)
    {
        const DirectedEdgeEntry& entry = edges[index];
        // ゴースト g = (q, p, ∞): 辺 0 = (p, ∞) は最初の頂点が p のゴースト（境界辺 x→p のもの）と、
        // 辺 1 = (∞, q) は辺 0 が (q, ∞) のゴースト（境界辺 q→y のもの）と共有します。後者は前者の逆で設定されます。
        const TriangleIndex ghost = ghostByFirstVertex[entry.m_Destination];
        const TriangleIndex previous = ghostByFirstVertex[entry.m_Origin];
        result.SetNeighbor(ghost, 0, previous);
        result.SetNeighbor(previous, 1, ghost);
    }
    return result;
}

GeometryResult<void> ValidateTriangleConnectivity(const TriangleConnectivity2D& connectivity)
{
    const std::uint32_t slotCount = connectivity.GetSlotCount();
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (connectivity.IsAlive(t) == false)
        {
            continue;
        }
        int infiniteCount = 0;
        for (int i = 0; i < 3; ++i)
        {
            const VertexIndex v = connectivity.GetVertex(t, i);
            if (v.IsValid() == false || v == connectivity.GetVertex(t, NextIndex(i)))
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            if (v == TriangleConnectivity2D::InfiniteVertex)
            {
                ++infiniteCount;
            }
        }
        if (infiniteCount > 1)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
        }
        for (int i = 0; i < 3; ++i)
        {
            const TriangleIndex n = connectivity.GetNeighbor(t, i);
            if (connectivity.IsAlive(n) == false || n == t)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            const int j = connectivity.FindNeighbor(n, t);
            if (j < 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
            const VertexIndex a = connectivity.GetVertex(t, NextIndex(i));
            const VertexIndex b = connectivity.GetVertex(t, PreviousIndex(i));
            if (connectivity.GetVertex(n, NextIndex(j)) != b || connectivity.GetVertex(n, PreviousIndex(j)) != a)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, slot);
            }
        }
    }
    const std::uint32_t vertexCount = connectivity.GetVertexRecordCount();
    for (std::uint32_t v = 0; v < vertexCount; ++v)
    {
        const VertexIndex vertex{v};
        const TriangleIndex t = connectivity.GetVertexTriangle(vertex);
        if (t.IsValid() == false)
        {
            continue;
        }
        if (connectivity.IsAlive(t) == false || connectivity.FindVertex(t, vertex) < 0)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
        }
        const auto star = connectivity.CollectVertexStar(vertex);
        if (star.HasValue() == false)
        {
            return MakeGeometryError(star.GetError());
        }
    }
    return {};
}

GeometryResult<TriangleQuadEdgeConversion> ConvertToQuadEdge(const TriangleConnectivity2D& connectivity)
{
    const auto valid = ValidateTriangleConnectivity(connectivity);
    if (valid.HasValue() == false)
    {
        return MakeGeometryError(valid.GetError());
    }
    TriangleQuadEdgeConversion result;
    const std::uint32_t slotCount = connectivity.GetSlotCount();
    // 三角形スロット × 3 辺ごとに、その三角形内の向き (v[i+1] → v[i+2]) の向き付き辺を記録します。
    std::vector<QuadEdgeRef> edgeOfTriangle(static_cast<std::size_t>(slotCount) * 3u);
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (connectivity.IsAlive(t) == false)
        {
            continue;
        }
        for (int i = 0; i < 3; ++i)
        {
            const VertexIndex a = connectivity.GetVertex(t, NextIndex(i));
            const VertexIndex b = connectivity.GetVertex(t, PreviousIndex(i));
            if (a == TriangleConnectivity2D::InfiniteVertex || b == TriangleConnectivity2D::InfiniteVertex)
            {
                continue;
            }
            const TriangleIndex n = connectivity.GetNeighbor(t, i);
            // 各無向辺はスロット番号の小さい側で 1 回だけ作ります。
            if (n.m_Value < slot)
            {
                continue;
            }
            const auto created = result.m_Mesh.MakeEdge();
            if (created.HasValue() == false)
            {
                return MakeGeometryError(created.GetError());
            }
            const QuadEdgeRef e = *created;
            result.m_Mesh.SetEndpoints(e, a, b);
            const FaceIndex leftFace = connectivity.IsGhost(t) == true ? FaceIndex::Invalid() : FaceIndex{slot};
            const FaceIndex rightFace = connectivity.IsGhost(n) == true ? FaceIndex::Invalid() : FaceIndex{n.m_Value};
            result.m_Mesh.SetFaces(e, leftFace, rightFace);
            edgeOfTriangle[static_cast<std::size_t>(slot) * 3u + static_cast<std::size_t>(i)] = e;
            const int j = connectivity.FindNeighbor(n, t);
            edgeOfTriangle[static_cast<std::size_t>(n.m_Value) * 3u + static_cast<std::size_t>(j)] = e.Sym();
        }
    }
    // 各頂点の出る辺を星の反時計回りの順に Splice でつなぎ、Onext の輪にします。Splice は双対側（面の輪）も同時に更新します。
    const std::uint32_t vertexCount = connectivity.GetVertexRecordCount();
    std::vector<QuadEdgeRef> ring;
    for (std::uint32_t v = 0; v < vertexCount; ++v)
    {
        const VertexIndex vertex{v};
        if (connectivity.GetVertexTriangle(vertex).IsValid() == false)
        {
            continue;
        }
        const auto star = connectivity.CollectVertexStar(vertex);
        if (star.HasValue() == false)
        {
            return MakeGeometryError(star.GetError());
        }
        ring.clear();
        for (const TriangleIndex t : *star)
        {
            const int k = connectivity.FindVertex(t, vertex);
            // t = (v, a, b) で v→a は辺 PreviousIndex(k)（v[k] → v[k+1]）です。
            const QuadEdgeRef e = edgeOfTriangle[static_cast<std::size_t>(t.m_Value) * 3u + static_cast<std::size_t>(PreviousIndex(k))];
            if (e.IsValid() == true)
            {
                ring.push_back(e);
            }
        }
        for (std::size_t k = 1; k < ring.size(); ++k)
        {
            const auto spliced = result.m_Mesh.Splice(ring[k - 1u], ring[k]);
            if (spliced.HasValue() == false)
            {
                return MakeGeometryError(spliced.GetError());
            }
        }
    }
    result.m_TriangleEdges.assign(slotCount, QuadEdgeRef{});
    for (std::uint32_t slot = 0; slot < slotCount; ++slot)
    {
        const TriangleIndex t{slot};
        if (connectivity.IsAlive(t) == false || connectivity.IsGhost(t) == true)
        {
            continue;
        }
        // 辺 v[0]→v[1] は辺 2 です。
        result.m_TriangleEdges[slot] = edgeOfTriangle[static_cast<std::size_t>(slot) * 3u + 2u];
    }
    return result;
}
}
