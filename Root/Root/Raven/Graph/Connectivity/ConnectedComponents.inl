#pragma once

namespace Raven::graph
{
template<AdjacencyView TGraph>
GraphResult<ConnectedComponentsResult> ConnectedComponents(const TGraph& graph)
{
    ConnectedComponentsResult result;
    const GraphResult<void> status = ConnectedComponents(graph, result);
    if (status.HasValue() == false)
    {
        return MakeGraphError(status.GetError());
    }
    // 局所変数の return は暗黙に move されます（C++20 以降、変換構築子 GraphResult(TValue&&) にも適用）。
    return result;
}

template<AdjacencyView TGraph>
GraphResult<void> ConnectedComponents(const TGraph& graph, ConnectedComponentsResult& result)
{
    // 失敗時に途中結果を成功データとして残さないよう、結果を空にします（配列の容量は保持します）。
    const auto clearResult = [&result]()
    {
        result.m_ComponentCount = 0;
        result.m_ComponentOf.clear();
        result.m_Vertices.clear();
        result.m_ComponentOffsets.clear();
    };

    if (graph.GetDirection() != GraphDirection::Undirected)
    {
        clearResult();
        return MakeGraphError(GraphStatus::InvalidDirection);
    }

    const std::size_t vertexCount = graph.GetVertexCount();
    result.m_ComponentCount = 0;
    result.m_ComponentOf.assign(vertexCount, ConnectedComponentsResult::NoComponent);
    result.m_Vertices.clear();
    result.m_Vertices.reserve(vertexCount);
    result.m_ComponentOffsets.clear();
    result.m_ComponentOffsets.push_back(0);

    // 最小の未割当頂点から順に、その頂点を含む成分を BFS で列挙します。
    for (VertexIndex root = 0; root < vertexCount; ++root)
    {
        if (result.m_ComponentOf[root] != ConnectedComponentsResult::NoComponent)
        {
            continue;
        }
        const std::size_t component = result.m_ComponentCount;
        result.m_ComponentOf[root] = component;
        result.m_Vertices.push_back(root);

        // m_Vertices の [head, size) がこの成分の FIFO キューです。各頂点は割当時に 1 回だけ追加されます。
        for (std::size_t head = result.m_ComponentOffsets[component]; head < result.m_Vertices.size(); ++head)
        {
            const VertexIndex vertex = result.m_Vertices[head];
            for (auto&& neighborValue : graph.GetOutNeighbors(vertex))
            {
                const VertexIndex neighbor = neighborValue;
                // 信頼済み view の範囲外隣接は、配列を引く前に拒否します。
                if (neighbor >= vertexCount)
                {
                    clearResult();
                    return MakeGraphError(GraphStatus::InvalidVertex, vertex);
                }
                if (result.m_ComponentOf[neighbor] != ConnectedComponentsResult::NoComponent)
                {
                    continue;
                }
                result.m_ComponentOf[neighbor] = component;
                result.m_Vertices.push_back(neighbor);
            }
        }
        result.m_ComponentOffsets.push_back(result.m_Vertices.size());
        ++result.m_ComponentCount;
    }
    return {};
}
}
