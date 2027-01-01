#pragma once

namespace Raven::ph
{

template <class Vertex>
TriangleMeshView TriangleMeshView::FromVertices(
    std::span<const Vertex> vertices,
    math::Vec3 Vertex::* pPosition,
    std::span<const uint32_t> indices)
{
    TriangleMeshView view;
    view.m_Indices = indices;
    if (vertices.empty() == false)
    {
        // 先頭頂点の位置メンバーを起点にし、頂点構造体の大きさずつ進めて各位置を読みます。
        view.m_pPositions = reinterpret_cast<const std::byte*>(&(vertices.front().*pPosition));
        view.m_Stride = sizeof(Vertex);
        view.m_VertexCount = vertices.size();
    }
    return view;
}

} // namespace Raven::ph
