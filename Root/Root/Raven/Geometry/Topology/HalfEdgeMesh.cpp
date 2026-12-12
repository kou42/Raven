#include "Raven/Geometry/Topology/HalfEdgeMesh.h"
#include <algorithm>
#include <utility>

namespace Raven::geometry
{
namespace
{
// 無向辺のキーで半辺を並べ、同じ辺を共有する半辺を隣接させるための要素です。
// ハッシュではなくソートを使い、結果（エラーで報告する要素を含む）が入力だけで決まるようにしています。
struct EdgeSortKey
{
    std::uint32_t m_Low;
    std::uint32_t m_High;
    std::uint32_t m_HalfEdge;

    friend auto operator<=>(const EdgeSortKey&, const EdgeSortKey&) = default;
};

// 頂点の周りを twin(prev(h)) で回った輪の長さを数えます。limit を超えたら打ち切ります（破損した配列で無限ループしないため）。
std::uint32_t CountRing(const HalfEdgeArrays& arrays, const std::vector<HalfEdgeIndex>& prev, HalfEdgeIndex start, std::uint32_t limit)
{
    std::uint32_t count = 0;
    HalfEdgeIndex current = start;
    do
    {
        ++count;
        if (count > limit)
        {
            return count;
        }
        current = arrays.m_Twin[prev[current.m_Value].m_Value];
    } while (current != start);
    return count;
}

// 生の配列の整合性を検証し、成功時は prev（next の逆写像）を返します。検証項目:
// 1. 配列の長さが揃っている。半辺数・頂点数・面数が Index の上限未満。
// 2. 番号が範囲内（境界半辺の面と孤立頂点の半辺だけ無効値を許す）。
// 3. twin は不動点のない対合（twin(twin(h)) = h、twin(h) != h）で、twin の両端が逆向き（origin(twin(h)) = origin(next(h))）。
// 4. next は全単射で、next でつながる半辺は同じ面（または同じく境界）に属する。
// 5. 各面の代表半辺から next で回った輪がその面の半辺をすべて含み、長さが 3 以上。
// 6. 頂点の代表半辺の始点がその頂点で、頂点の周りの輪がその頂点から出る半辺をすべて含む（含まなければ非多様体頂点）。
GeometryResult<std::vector<HalfEdgeIndex>> ValidateArrays(const HalfEdgeArrays& arrays)
{
    const std::size_t halfEdgeCount = arrays.m_Twin.size();
    const std::size_t vertexCount = arrays.m_VertexHalfEdge.size();
    const std::size_t faceCount = arrays.m_FaceHalfEdge.size();
    if (halfEdgeCount >= HalfEdgeIndex::InvalidValue || vertexCount >= VertexIndex::InvalidValue || faceCount >= FaceIndex::InvalidValue)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    if (arrays.m_Next.size() != halfEdgeCount || arrays.m_Origin.size() != halfEdgeCount || arrays.m_Face.size() != halfEdgeCount)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }

    for (std::size_t h = 0; h < halfEdgeCount; ++h)
    {
        if (arrays.m_Twin[h].m_Value >= halfEdgeCount || arrays.m_Next[h].m_Value >= halfEdgeCount || arrays.m_Origin[h].m_Value >= vertexCount)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, h);
        }
        if (arrays.m_Face[h].IsValid() == true && arrays.m_Face[h].m_Value >= faceCount)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, h);
        }
    }

    std::vector<HalfEdgeIndex> prev(halfEdgeCount);
    for (std::size_t h = 0; h < halfEdgeCount; ++h)
    {
        const HalfEdgeIndex twin = arrays.m_Twin[h];
        if (twin.m_Value == h || arrays.m_Twin[twin.m_Value].m_Value != h)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, h);
        }
        const HalfEdgeIndex next = arrays.m_Next[h];
        if (arrays.m_Origin[twin.m_Value] != arrays.m_Origin[next.m_Value])
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, h);
        }
        if (arrays.m_Face[next.m_Value] != arrays.m_Face[h])
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, h);
        }
        // 2 つの半辺が同じ next を持つなら next は全単射ではありません。
        if (prev[next.m_Value].IsValid() == true)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, h);
        }
        prev[next.m_Value] = HalfEdgeIndex{static_cast<std::uint32_t>(h)};
    }

    // 面ごとの半辺数を数え、代表半辺からの輪の長さと比べます。
    std::vector<std::uint32_t> faceHalfEdgeCount(faceCount, 0);
    for (std::size_t h = 0; h < halfEdgeCount; ++h)
    {
        if (arrays.m_Face[h].IsValid() == true)
        {
            ++faceHalfEdgeCount[arrays.m_Face[h].m_Value];
        }
    }
    for (std::size_t f = 0; f < faceCount; ++f)
    {
        const HalfEdgeIndex start = arrays.m_FaceHalfEdge[f];
        if (start.m_Value >= halfEdgeCount || arrays.m_Face[start.m_Value].m_Value != f)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, f);
        }
        std::uint32_t length = 0;
        HalfEdgeIndex current = start;
        do
        {
            ++length;
            current = arrays.m_Next[current.m_Value];
        } while (current != start && length <= faceHalfEdgeCount[f]);
        if (length != faceHalfEdgeCount[f] || length < 3)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, f);
        }
    }

    std::vector<std::uint32_t> outgoingCount(vertexCount, 0);
    for (std::size_t h = 0; h < halfEdgeCount; ++h)
    {
        ++outgoingCount[arrays.m_Origin[h].m_Value];
    }
    for (std::size_t v = 0; v < vertexCount; ++v)
    {
        const HalfEdgeIndex start = arrays.m_VertexHalfEdge[v];
        if (start.IsValid() == false)
        {
            if (outgoingCount[v] != 0)
            {
                return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
            }
            continue;
        }
        if (start.m_Value >= halfEdgeCount || arrays.m_Origin[start.m_Value].m_Value != v)
        {
            return MakeGeometryError(GeometryStatus::BrokenConnectivity, v);
        }
        if (CountRing(arrays, prev, start, outgoingCount[v]) != outgoingCount[v])
        {
            return MakeGeometryError(GeometryStatus::NonManifoldVertex, v);
        }
    }
    return prev;
}
}

GeometryResult<HalfEdgeMesh> HalfEdgeMesh::Build(std::uint32_t vertexCount, const PolygonList& polygons)
{
    const auto validation = ValidatePolygonList(polygons, vertexCount);
    if (validation.HasValue() == false)
    {
        return MakeGeometryError(validation.GetError());
    }

    const std::uint32_t faceCount = polygons.GetFaceCount();
    const std::uint32_t interiorCount = static_cast<std::uint32_t>(polygons.m_Indices.size());

    HalfEdgeArrays arrays;
    arrays.m_Twin.assign(interiorCount, HalfEdgeIndex::Invalid());
    arrays.m_Next.resize(interiorCount);
    arrays.m_Origin.resize(interiorCount);
    arrays.m_Face.resize(interiorCount);
    arrays.m_FaceHalfEdge.resize(faceCount);
    arrays.m_VertexHalfEdge.assign(vertexCount, HalfEdgeIndex::Invalid());

    // 内部半辺: m_Indices の位置 i の頂点から、同じ面の次の頂点へ向かう半辺を番号 i とします。
    std::vector<std::uint32_t> targets(interiorCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        const std::uint32_t begin = polygons.m_FaceStarts[face];
        const std::uint32_t end = polygons.m_FaceStarts[face + 1];
        arrays.m_FaceHalfEdge[face] = HalfEdgeIndex{begin};
        for (std::uint32_t i = begin; i < end; ++i)
        {
            const std::uint32_t next = i + 1 == end ? begin : i + 1;
            arrays.m_Next[i] = HalfEdgeIndex{next};
            arrays.m_Origin[i] = VertexIndex{polygons.m_Indices[i]};
            arrays.m_Face[i] = FaceIndex{face};
            targets[i] = polygons.m_Indices[next];
        }
    }

    // 半辺が属する面番号を返します（エラーで報告する要素に使います）。
    const auto faceOf = [&arrays](std::uint32_t halfEdge)
    {
        return arrays.m_Face[halfEdge].m_Value;
    };

    std::vector<EdgeSortKey> keys(interiorCount);
    for (std::uint32_t i = 0; i < interiorCount; ++i)
    {
        const std::uint32_t origin = polygons.m_Indices[i];
        keys[i] = EdgeSortKey{std::min(origin, targets[i]), std::max(origin, targets[i]), i};
    }
    std::sort(keys.begin(), keys.end());

    std::vector<std::uint32_t> boundaryInterior;
    for (std::size_t groupBegin = 0; groupBegin < keys.size();)
    {
        std::size_t groupEnd = groupBegin + 1;
        while (groupEnd < keys.size() && keys[groupEnd].m_Low == keys[groupBegin].m_Low && keys[groupEnd].m_High == keys[groupBegin].m_High)
        {
            ++groupEnd;
        }
        const std::size_t groupSize = groupEnd - groupBegin;
        if (groupSize >= 3)
        {
            return MakeGeometryError(GeometryStatus::NonManifoldEdge, faceOf(keys[groupBegin + 2].m_HalfEdge));
        }
        if (groupSize == 2)
        {
            const std::uint32_t a = keys[groupBegin].m_HalfEdge;
            const std::uint32_t b = keys[groupBegin + 1].m_HalfEdge;
            if (arrays.m_Origin[a] == arrays.m_Origin[b])
            {
                return MakeGeometryError(GeometryStatus::InconsistentOrientation, faceOf(b));
            }
            arrays.m_Twin[a] = HalfEdgeIndex{b};
            arrays.m_Twin[b] = HalfEdgeIndex{a};
        }
        else
        {
            boundaryInterior.push_back(keys[groupBegin].m_HalfEdge);
        }
        groupBegin = groupEnd;
    }

    if (static_cast<std::uint64_t>(interiorCount) + boundaryInterior.size() >= HalfEdgeIndex::InvalidValue)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }

    // 境界半辺: 内部半辺 u → v の相手として v → u の境界半辺を追加します。内部半辺の番号順に追加して決定的にします。
    std::sort(boundaryInterior.begin(), boundaryInterior.end());
    std::vector<HalfEdgeIndex> boundaryOutgoing(vertexCount, HalfEdgeIndex::Invalid());
    for (const std::uint32_t interior : boundaryInterior)
    {
        const std::uint32_t boundary = static_cast<std::uint32_t>(arrays.m_Twin.size());
        const std::uint32_t origin = targets[interior];
        arrays.m_Twin[interior] = HalfEdgeIndex{boundary};
        arrays.m_Twin.push_back(HalfEdgeIndex{interior});
        arrays.m_Origin.push_back(VertexIndex{origin});
        arrays.m_Face.push_back(FaceIndex::Invalid());
        arrays.m_Next.push_back(HalfEdgeIndex::Invalid());
        // 1 つの頂点から境界半辺が 2 本以上出るなら、その頂点で境界ループが接しており（蝶ネクタイ型）、次の境界半辺を一意に決められません。
        if (boundaryOutgoing[origin].IsValid() == true)
        {
            return MakeGeometryError(GeometryStatus::NonManifoldVertex, origin);
        }
        boundaryOutgoing[origin] = HalfEdgeIndex{boundary};
    }
    // 境界半辺 v → u の次は、u から出る境界半辺です。
    for (std::uint32_t boundary = interiorCount; boundary < arrays.m_Twin.size(); ++boundary)
    {
        const std::uint32_t target = arrays.m_Origin[arrays.m_Twin[boundary].m_Value].m_Value;
        arrays.m_Next[boundary] = boundaryOutgoing[target];
    }

    // 頂点の代表半辺: 境界頂点は境界半辺、それ以外は番号が最小の出ていく半辺です。
    for (std::uint32_t h = 0; h < interiorCount; ++h)
    {
        HalfEdgeIndex& representative = arrays.m_VertexHalfEdge[arrays.m_Origin[h].m_Value];
        if (representative.IsValid() == false)
        {
            representative = HalfEdgeIndex{h};
        }
    }
    for (std::uint32_t v = 0; v < vertexCount; ++v)
    {
        if (boundaryOutgoing[v].IsValid() == true)
        {
            arrays.m_VertexHalfEdge[v] = boundaryOutgoing[v];
        }
    }

    // 閉じた扇が複数ある頂点（2 つの円錐の頂点が接する場合など）は、ここまでの検査では見つからないため、
    // FromArrays の頂点周りの輪の検査で NonManifoldVertex として検出します。
    return FromArrays(std::move(arrays));
}

GeometryResult<HalfEdgeMesh> HalfEdgeMesh::FromArrays(HalfEdgeArrays arrays)
{
    auto prev = ValidateArrays(arrays);
    if (prev.HasValue() == false)
    {
        return MakeGeometryError(prev.GetError());
    }
    HalfEdgeMesh mesh;
    mesh.m_Arrays = std::move(arrays);
    mesh.m_Prev = std::move(*prev);
    return mesh;
}

std::uint32_t HalfEdgeMesh::GetVertexCount() const
{
    return static_cast<std::uint32_t>(m_Arrays.m_VertexHalfEdge.size());
}

std::uint32_t HalfEdgeMesh::GetHalfEdgeCount() const
{
    return static_cast<std::uint32_t>(m_Arrays.m_Twin.size());
}

std::uint32_t HalfEdgeMesh::GetEdgeCount() const
{
    return GetHalfEdgeCount() / 2;
}

std::uint32_t HalfEdgeMesh::GetFaceCount() const
{
    return static_cast<std::uint32_t>(m_Arrays.m_FaceHalfEdge.size());
}

HalfEdgeIndex HalfEdgeMesh::GetTwin(HalfEdgeIndex halfEdge) const
{
    return m_Arrays.m_Twin[halfEdge.m_Value];
}

HalfEdgeIndex HalfEdgeMesh::GetNext(HalfEdgeIndex halfEdge) const
{
    return m_Arrays.m_Next[halfEdge.m_Value];
}

HalfEdgeIndex HalfEdgeMesh::GetPrev(HalfEdgeIndex halfEdge) const
{
    return m_Prev[halfEdge.m_Value];
}

VertexIndex HalfEdgeMesh::GetOrigin(HalfEdgeIndex halfEdge) const
{
    return m_Arrays.m_Origin[halfEdge.m_Value];
}

VertexIndex HalfEdgeMesh::GetTarget(HalfEdgeIndex halfEdge) const
{
    return m_Arrays.m_Origin[m_Arrays.m_Twin[halfEdge.m_Value].m_Value];
}

FaceIndex HalfEdgeMesh::GetFace(HalfEdgeIndex halfEdge) const
{
    return m_Arrays.m_Face[halfEdge.m_Value];
}

bool HalfEdgeMesh::IsBoundary(HalfEdgeIndex halfEdge) const
{
    return m_Arrays.m_Face[halfEdge.m_Value].IsValid() == false;
}

HalfEdgeIndex HalfEdgeMesh::RotateAroundOrigin(HalfEdgeIndex halfEdge) const
{
    return GetTwin(GetPrev(halfEdge));
}

HalfEdgeIndex HalfEdgeMesh::GetVertexHalfEdge(VertexIndex vertex) const
{
    return m_Arrays.m_VertexHalfEdge[vertex.m_Value];
}

bool HalfEdgeMesh::IsBoundaryVertex(VertexIndex vertex) const
{
    const HalfEdgeIndex halfEdge = GetVertexHalfEdge(vertex);
    return halfEdge.IsValid() == true && IsBoundary(halfEdge) == true;
}

bool HalfEdgeMesh::IsIsolatedVertex(VertexIndex vertex) const
{
    return GetVertexHalfEdge(vertex).IsValid() == false;
}

HalfEdgeIndex HalfEdgeMesh::GetFaceHalfEdge(FaceIndex face) const
{
    return m_Arrays.m_FaceHalfEdge[face.m_Value];
}

std::vector<HalfEdgeIndex> HalfEdgeMesh::GetBoundaryLoops() const
{
    std::vector<HalfEdgeIndex> loops;
    std::vector<bool> isVisited(GetHalfEdgeCount(), false);
    for (std::uint32_t h = 0; h < GetHalfEdgeCount(); ++h)
    {
        if (isVisited[h] == true || IsBoundary(HalfEdgeIndex{h}) == false)
        {
            continue;
        }
        loops.push_back(HalfEdgeIndex{h});
        HalfEdgeIndex current{h};
        do
        {
            isVisited[current.m_Value] = true;
            current = GetNext(current);
        } while (current.m_Value != h);
    }
    return loops;
}

PolygonList HalfEdgeMesh::ToPolygonList() const
{
    PolygonList polygons;
    polygons.m_Indices.reserve(GetHalfEdgeCount());
    polygons.m_FaceStarts.reserve(GetFaceCount() + 1);
    for (std::uint32_t f = 0; f < GetFaceCount(); ++f)
    {
        const HalfEdgeIndex start = GetFaceHalfEdge(FaceIndex{f});
        HalfEdgeIndex current = start;
        do
        {
            polygons.m_Indices.push_back(GetOrigin(current).m_Value);
            current = GetNext(current);
        } while (current != start);
        polygons.m_FaceStarts.push_back(static_cast<std::uint32_t>(polygons.m_Indices.size()));
    }
    return polygons;
}

const HalfEdgeArrays& HalfEdgeMesh::GetArrays() const
{
    return m_Arrays;
}
}
