#pragma once
#include <algorithm>

namespace Raven::graph
{
template<AdjacencyView TGraph>
GraphResult<DepthFirstSearchResult> DepthFirstSearch(const TGraph& graph, VertexIndex start)
{
    DepthFirstSearchResult result;
    DepthFirstSearchWorkspace workspace;
    const GraphResult<void> status = DepthFirstSearch(graph, start, result, workspace);
    if (status.HasValue() == false)
    {
        return MakeGraphError(status.GetError());
    }
    // 局所変数の return は暗黙に move されます（C++20 以降、変換構築子 GraphResult(TValue&&) にも適用）。
    return result;
}

template<AdjacencyView TGraph>
GraphResult<void> DepthFirstSearch(const TGraph& graph, VertexIndex start, DepthFirstSearchResult& result, DepthFirstSearchWorkspace& workspace)
{
    // 失敗時に途中結果を成功データとして残さないよう、結果を空にします（配列の容量は保持します）。
    const auto clearResult = [&result]()
    {
        result.m_Start = 0;
        result.m_Order.clear();
        result.m_Parent.clear();
        result.m_OrderIndex.clear();
    };

    const std::size_t vertexCount = graph.GetVertexCount();
    workspace.m_Stack.clear();
    workspace.m_Pending.clear();
    workspace.m_PeakStackSize = 0;
    if (start >= vertexCount)
    {
        clearResult();
        return MakeGraphError(GraphStatus::InvalidVertex, start);
    }

    result.m_Start = start;
    result.m_Order.clear();
    result.m_Order.reserve(vertexCount);
    result.m_Parent.assign(vertexCount, DepthFirstSearchResult::NoParent);
    result.m_OrderIndex.assign(vertexCount, DepthFirstSearchResult::Unreached);
    workspace.m_IsRegistered.assign(vertexCount, 0);

    workspace.m_IsRegistered[start] = 1;
    workspace.m_Stack.push_back(start);
    workspace.m_PeakStackSize = 1;

    while (workspace.m_Stack.empty() == false)
    {
        const VertexIndex vertex = workspace.m_Stack.back();
        workspace.m_Stack.pop_back();
        result.m_OrderIndex[vertex] = result.m_Order.size();
        result.m_Order.push_back(vertex);

        // 出隣接は 1 回だけ列挙し、未登録の隣接だけを集めます。登録済みの頂点（stack 上・到達済み）は再登録しません。
        workspace.m_Pending.clear();
        for (auto&& neighborValue : graph.GetOutNeighbors(vertex))
        {
            const VertexIndex neighbor = neighborValue;
            // 信頼済み view の範囲外隣接は、配列を引く前に拒否します。
            if (neighbor >= vertexCount)
            {
                clearResult();
                workspace.m_Stack.clear();
                workspace.m_Pending.clear();
                return MakeGraphError(GraphStatus::InvalidVertex, vertex);
            }
            if (workspace.m_IsRegistered[neighbor] != 0)
            {
                continue;
            }
            workspace.m_IsRegistered[neighbor] = 1;
            result.m_Parent[neighbor] = vertex;
            workspace.m_Pending.push_back(neighbor);
        }

        // 逆順に積むと、隣接順で先の頂点が先に取り出されます。
        for (auto pendingIt = workspace.m_Pending.rbegin(); pendingIt != workspace.m_Pending.rend(); ++pendingIt)
        {
            workspace.m_Stack.push_back(*pendingIt);
        }
        workspace.m_PeakStackSize = std::max(workspace.m_PeakStackSize, workspace.m_Stack.size());
    }
    return {};
}
}
