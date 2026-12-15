#pragma once

namespace Raven::graph
{
template<AdjacencyView TGraph>
GraphResult<BreadthFirstSearchResult> BreadthFirstSearch(const TGraph& graph, VertexIndex start)
{
    BreadthFirstSearchResult result;
    const GraphResult<void> status = BreadthFirstSearch(graph, start, result);
    if (status.HasValue() == false)
    {
        return MakeGraphError(status.GetError());
    }
    // 局所変数の return は暗黙に move されます（C++20 以降、変換構築子 GraphResult(TValue&&) にも適用）。
    return result;
}

template<AdjacencyView TGraph>
GraphResult<void> BreadthFirstSearch(const TGraph& graph, VertexIndex start, BreadthFirstSearchResult& result)
{
    // 失敗時に途中結果を成功データとして残さないよう、結果を空にします（配列の容量は保持します）。
    const auto clearResult = [&result]()
    {
        result.m_Start = 0;
        result.m_Order.clear();
        result.m_Parent.clear();
        result.m_Distance.clear();
    };

    const std::size_t vertexCount = graph.GetVertexCount();
    if (start >= vertexCount)
    {
        clearResult();
        return MakeGraphError(GraphStatus::InvalidVertex, start);
    }

    result.m_Start = start;
    result.m_Order.clear();
    result.m_Order.reserve(vertexCount);
    result.m_Parent.assign(vertexCount, BreadthFirstSearchResult::NoParent);
    result.m_Distance.assign(vertexCount, BreadthFirstSearchResult::Unreached);

    result.m_Distance[start] = 0;
    result.m_Order.push_back(start);

    // m_Order の [head, size) が FIFO キューです。各頂点は最初に発見されたときに 1 回だけ追加されるので、
    // m_Order の要素数は V を超えません。
    for (std::size_t head = 0; head < result.m_Order.size(); ++head)
    {
        const VertexIndex vertex = result.m_Order[head];
        const std::size_t nextDistance = result.m_Distance[vertex] + 1;
        for (auto&& neighborValue : graph.GetOutNeighbors(vertex))
        {
            const VertexIndex neighbor = neighborValue;
            // 信頼済み view の範囲外隣接は、配列を引く前に拒否します。
            if (neighbor >= vertexCount)
            {
                clearResult();
                return MakeGraphError(GraphStatus::InvalidVertex, vertex);
            }
            if (result.m_Distance[neighbor] != BreadthFirstSearchResult::Unreached)
            {
                continue;
            }
            result.m_Distance[neighbor] = nextDistance;
            result.m_Parent[neighbor] = vertex;
            result.m_Order.push_back(neighbor);
        }
    }
    return {};
}
}
