#include "Raven/Graph/Core/AdjacencySnapshot.h"
#include <algorithm>
#include <cassert>
#include <limits>
#include <utility>

namespace Raven::graph
{
namespace
{
// 無向隣接の対称性を調べるための、自己ループ以外の arc 1 件です。
// 端点を (小さい方, 大きい方) に正規化し、どちら向きの arc かを m_IsForward で区別します。
struct UndirectedArcKey
{
    VertexIndex m_Low = 0;
    VertexIndex m_High = 0;
    bool m_IsForward = false;
};

// 無向隣接の多重度が対称で、自己ループ arc が各頂点で偶数個であることを確かめます。
// 時間 O(A log A)、追加空間 O(A + V)（A は arc 数）。
GraphResult<void> ValidateUndirectedSymmetry(std::span<const std::size_t> offsets, std::span<const VertexIndex> targets)
{
    const std::size_t vertexCount = offsets.size() - 1;
    std::vector<std::size_t> selfLoopArcCounts(vertexCount, 0);
    std::vector<UndirectedArcKey> keys;
    keys.reserve(targets.size());
    for (VertexIndex source = 0; source < vertexCount; ++source)
    {
        for (std::size_t arc = offsets[source]; arc < offsets[source + 1]; ++arc)
        {
            const VertexIndex target = targets[arc];
            if (target == source)
            {
                ++selfLoopArcCounts[source];
                continue;
            }
            const bool isForward = source < target;
            keys.push_back(UndirectedArcKey{std::min(source, target), std::max(source, target), isForward});
        }
    }
    for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (selfLoopArcCounts[vertex] % 2 != 0)
        {
            return MakeGraphError(GraphStatus::InvalidConnectivity, vertex);
        }
    }

    // 同じ頂点対ごとに、順方向（low→high）と逆方向（high→low）の arc 数が一致するかを数えます。
    std::sort(keys.begin(), keys.end(), [](const UndirectedArcKey& lhs, const UndirectedArcKey& rhs)
    {
        if (lhs.m_Low != rhs.m_Low)
        {
            return lhs.m_Low < rhs.m_Low;
        }
        return lhs.m_High < rhs.m_High;
    });
    std::size_t begin = 0;
    while (begin < keys.size())
    {
        std::size_t end = begin;
        std::size_t forwardCount = 0;
        while (end < keys.size() && keys[end].m_Low == keys[begin].m_Low && keys[end].m_High == keys[begin].m_High)
        {
            if (keys[end].m_IsForward == true)
            {
                ++forwardCount;
            }
            ++end;
        }
        const std::size_t pairArcCount = end - begin;
        if (forwardCount * 2 != pairArcCount)
        {
            return MakeGraphError(GraphStatus::InvalidConnectivity, keys[begin].m_Low);
        }
        begin = end;
    }
    return {};
}
}

AdjacencySnapshot::AdjacencySnapshot(GraphDirection direction) : m_Direction(direction), m_Offsets(1, 0)
{
}

AdjacencySnapshot::AdjacencySnapshot(GraphDirection direction, std::vector<std::size_t>&& offsets, std::vector<VertexIndex>&& targets) : m_Direction(direction), m_Offsets(std::move(offsets)), m_Targets(std::move(targets))
{
}

GraphResult<AdjacencySnapshot> AdjacencySnapshot::CreateFromAdjacency(GraphDirection direction, std::span<const std::size_t> offsets, std::span<const VertexIndex> targets)
{
    // offset 配列の形を先に確かめます。以降の arc 走査はこの検証を前提に添字アクセスします。
    if (offsets.empty() == true || offsets.front() != 0 || offsets.back() != targets.size())
    {
        return MakeGraphError(GraphStatus::InvalidConnectivity);
    }
    const std::size_t vertexCount = offsets.size() - 1;
    for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (offsets[vertex + 1] < offsets[vertex])
        {
            return MakeGraphError(GraphStatus::InvalidConnectivity, vertex);
        }
    }
    for (std::size_t arc = 0; arc < targets.size(); ++arc)
    {
        if (targets[arc] >= vertexCount)
        {
            return MakeGraphError(GraphStatus::InvalidVertex, arc);
        }
    }
    if (direction == GraphDirection::Undirected)
    {
        GraphResult<void> symmetry = ValidateUndirectedSymmetry(offsets, targets);
        if (symmetry.HasValue() == false)
        {
            return MakeGraphError(symmetry.GetError());
        }
    }
    std::vector<std::size_t> ownedOffsets(offsets.begin(), offsets.end());
    std::vector<VertexIndex> ownedTargets(targets.begin(), targets.end());
    return AdjacencySnapshot(direction, std::move(ownedOffsets), std::move(ownedTargets));
}

GraphResult<AdjacencySnapshot> AdjacencySnapshot::CreateFromEdges(GraphDirection direction, std::size_t vertexCount, std::span<const AdjacencyEdge> edges)
{
    constexpr std::size_t maxSize = std::numeric_limits<std::size_t>::max();
    if (vertexCount == maxSize)
    {
        return MakeGraphError(GraphStatus::CapacityExceeded);
    }
    const std::size_t arcsPerEdge = direction == GraphDirection::Undirected ? 2 : 1;
    if (edges.size() > maxSize / arcsPerEdge)
    {
        return MakeGraphError(GraphStatus::CapacityExceeded);
    }
    for (std::size_t edge = 0; edge < edges.size(); ++edge)
    {
        if (edges[edge].m_Source >= vertexCount || edges[edge].m_Target >= vertexCount)
        {
            return MakeGraphError(GraphStatus::InvalidVertex, edge);
        }
    }

    // 頂点ごとの出 arc 数を数え、累積和で offset を作ってから、入力順に arc を書き込みます（隣接順 = 入力順）。
    std::vector<std::size_t> offsets(vertexCount + 1, 0);
    for (const AdjacencyEdge& edge : edges)
    {
        ++offsets[edge.m_Source + 1];
        if (direction == GraphDirection::Undirected)
        {
            ++offsets[edge.m_Target + 1];
        }
    }
    for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
    {
        offsets[vertex + 1] += offsets[vertex];
    }
    std::vector<VertexIndex> targets(offsets.back(), 0);
    std::vector<std::size_t> cursors(offsets.begin(), offsets.end() - 1);
    for (const AdjacencyEdge& edge : edges)
    {
        targets[cursors[edge.m_Source]] = edge.m_Target;
        ++cursors[edge.m_Source];
        if (direction == GraphDirection::Undirected)
        {
            // 自己ループでは同じ頂点に 2 arc 目を書き込みます。
            targets[cursors[edge.m_Target]] = edge.m_Source;
            ++cursors[edge.m_Target];
        }
    }
    return AdjacencySnapshot(direction, std::move(offsets), std::move(targets));
}

std::size_t AdjacencySnapshot::GetVertexCount() const noexcept
{
    return m_Offsets.size() - 1;
}

std::size_t AdjacencySnapshot::GetArcCount() const noexcept
{
    return m_Targets.size();
}

GraphDirection AdjacencySnapshot::GetDirection() const noexcept
{
    return m_Direction;
}

std::span<const VertexIndex> AdjacencySnapshot::GetOutNeighbors(VertexIndex index) const&
{
    assert(index < GetVertexCount());
    const std::span<const VertexIndex> targets(m_Targets);
    return targets.subspan(m_Offsets[index], m_Offsets[index + 1] - m_Offsets[index]);
}

AdjacencySnapshot::VertexId AdjacencySnapshot::GetVertexId(VertexIndex index) const noexcept
{
    assert(index < GetVertexCount());
    return index;
}

std::optional<VertexIndex> AdjacencySnapshot::TryGetVertexIndex(VertexId id) const noexcept
{
    if (id >= GetVertexCount())
    {
        return std::nullopt;
    }
    return id;
}
}
