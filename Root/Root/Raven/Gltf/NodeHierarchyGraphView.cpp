// Raven/Gltf/NodeHierarchyGraphView.cpp
#include "Raven/Gltf/NodeHierarchyGraphView.h"

#include "Raven/Gltf/GltfDocument.h"
#include "Raven/Gltf/NodeHierarchy.h"

namespace Raven
{
namespace Gltf
{

NodeHierarchyGraphView::NodeHierarchyGraphView(const NodeHierarchy& hierarchy) noexcept
    : m_pHierarchy(&hierarchy)
{
}

std::size_t NodeHierarchyGraphView::GetVertexCount() const noexcept
{
    return m_pHierarchy->GetNodes().size();
}

graph::GraphDirection NodeHierarchyGraphView::GetDirection() const noexcept
{
    return graph::GraphDirection::Directed;
}

std::span<const graph::VertexIndex> NodeHierarchyGraphView::GetOutNeighbors(graph::VertexIndex index) const noexcept
{
    // Node::Children を複製せずに借用します。child の範囲・重複・自己ループは NodeHierarchy 構築時に拒否済みです。
    const std::vector<std::size_t>& children = m_pHierarchy->GetNodes()[index].Children;
    return std::span<const graph::VertexIndex>(children.data(), children.size());
}

std::optional<graph::VertexIndex> NodeHierarchyGraphView::TryGetParent(graph::VertexIndex index) const noexcept
{
    const std::size_t parentIndex = m_pHierarchy->GetNodes()[index].ParentIndex;
    if (parentIndex == InvalidGltfIndex)
    {
        return std::nullopt;
    }

    return parentIndex;
}

NodeHierarchyGraphView::VertexId NodeHierarchyGraphView::GetVertexId(graph::VertexIndex index) const noexcept
{
    return index;
}

std::optional<graph::VertexIndex> NodeHierarchyGraphView::TryGetVertexIndex(VertexId id) const noexcept
{
    if (id >= GetVertexCount())
    {
        return std::nullopt;
    }

    return id;
}

} // namespace Gltf
} // namespace Raven
