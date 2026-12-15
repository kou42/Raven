#pragma once

namespace Raven::graph
{
template<AdjacencyView TGraph>
GraphResult<TopologicalSortResult> TopologicalSort(const TGraph& graph)
{
    TopologicalSortResult result;
    TopologicalSortWorkspace workspace;
    const GraphResult<void> status = TopologicalSort(graph, result, workspace);
    if (status.HasValue() == false)
    {
        return MakeGraphError(status.GetError());
    }
    // 局所変数の return は暗黙に move されます（C++20 以降、変換構築子 GraphResult(TValue&&) にも適用）。
    return result;
}

template<AdjacencyView TGraph>
GraphResult<void> TopologicalSort(const TGraph& graph, TopologicalSortResult& result, TopologicalSortWorkspace& workspace)
{
    // 失敗時に途中結果を成功データとして残さないよう、結果を空にします（配列の容量は保持します）。
    const auto clearResult = [&result]()
    {
        result.m_Order.clear();
        result.m_Position.clear();
    };

    if (graph.GetDirection() != GraphDirection::Directed)
    {
        clearResult();
        return MakeGraphError(GraphStatus::InvalidDirection);
    }

    const std::size_t vertexCount = graph.GetVertexCount();
    std::vector<std::size_t>& inDegree = workspace.m_InDegree;
    inDegree.assign(vertexCount, 0);

    // 1. 入次数を数えます。並行辺は arc ごとに数え、自己ループも自分自身の入次数に数えます。
    //    入次数は高々 arc 数で、arc 数は size_t で列挙できる範囲に収まるため加算は溢れません。
    for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
    {
        for (auto&& neighborValue : graph.GetOutNeighbors(vertex))
        {
            const VertexIndex neighbor = neighborValue;
            // 信頼済み view の範囲外隣接は、配列を引く前に拒否します。
            if (neighbor >= vertexCount)
            {
                clearResult();
                return MakeGraphError(GraphStatus::InvalidVertex, vertex);
            }
            ++inDegree[neighbor];
        }
    }

    // 2. 入次数 0 の頂点を添字の昇順に入れます。m_Order の [head, size) が FIFO キューで、各頂点は入次数が 0 になったときに 1 回だけ追加されます。
    result.m_Order.clear();
    result.m_Order.reserve(vertexCount);
    for (VertexIndex vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (inDegree[vertex] == 0)
        {
            result.m_Order.push_back(vertex);
        }
    }

    // 3. 先頭から順に取り出し、出隣接の入次数を隣接順に減らします。
    for (std::size_t head = 0; head < result.m_Order.size(); ++head)
    {
        const VertexIndex vertex = result.m_Order[head];
        for (auto&& neighborValue : graph.GetOutNeighbors(vertex))
        {
            const VertexIndex neighbor = neighborValue;
            if (neighbor >= vertexCount)
            {
                clearResult();
                return MakeGraphError(GraphStatus::InvalidVertex, vertex);
            }
            // 1 回目の列挙と隣接が食い違う view で、符号なしの入次数が巻き戻るのを防ぎます。
            if (inDegree[neighbor] == 0)
            {
                clearResult();
                return MakeGraphError(GraphStatus::InvalidConnectivity, vertex);
            }
            --inDegree[neighbor];
            if (inDegree[neighbor] == 0)
            {
                result.m_Order.push_back(neighbor);
            }
        }
    }

    // 4. 全頂点が順序に入らなければ閉路があります。残った頂点は閉路の witness ではないため返しません。
    if (result.m_Order.size() != vertexCount)
    {
        clearResult();
        return MakeGraphError(GraphStatus::CycleDetected);
    }

    result.m_Position.assign(vertexCount, TopologicalSortResult::NoPosition);
    for (std::size_t position = 0; position < vertexCount; ++position)
    {
        result.m_Position[result.m_Order[position]] = position;
    }
    return {};
}
}
