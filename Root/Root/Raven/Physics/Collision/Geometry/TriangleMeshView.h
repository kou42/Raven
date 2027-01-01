#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "Raven/Math/MathVector.h"

namespace Raven::ph
{

struct TriangleIndices
{
    uint32_t IndexA = 0u;
    uint32_t IndexB = 0u;
    uint32_t IndexC = 0u;
};

// ============================================================================
// TriangleMeshView
// ============================================================================
// 頂点位置と三角形Indexを借用する、コピーしない入力です。
// 元の配列はこのViewを使う間、移動・解放せずに保持してください。Viewは寿命を延ばしません。
//
// Indexがある場合は3個ずつを1三角形とし、末尾の3個未満は無視します。
// Indexが空の場合は頂点3個ずつを1三角形として扱います。
// 範囲外のIndexを含む三角形は、TryGetTriangle()がfalseを返し、各計算から除外されます。
class TriangleMeshView
{
public:
    TriangleMeshView() = default;
    TriangleMeshView(std::span<const math::Vec3> positions, std::span<const uint32_t> indices);

    // 位置が頂点構造体のメンバーとして並ぶ配列を、位置だけの配列へ複製せずに参照します。
    template <class Vertex>
    static TriangleMeshView FromVertices(
        std::span<const Vertex> vertices,
        math::Vec3 Vertex::* pPosition,
        std::span<const uint32_t> indices);

    std::size_t GetVertexCount() const { return m_VertexCount; }
    std::span<const uint32_t> GetIndices() const { return m_Indices; }

    std::size_t GetTriangleCount() const
    {
        return (m_Indices.empty() == true ? m_VertexCount : m_Indices.size()) / 3u;
    }

    // vertexIndexは GetVertexCount() 未満であることが前提です。
    const math::Vec3& GetPosition(std::size_t vertexIndex) const
    {
        return *reinterpret_cast<const math::Vec3*>(m_pPositions + vertexIndex * m_Stride);
    }

    bool IsInRange(const TriangleIndices& triangle) const
    {
        return triangle.IndexA < m_VertexCount
            && triangle.IndexB < m_VertexCount
            && triangle.IndexC < m_VertexCount;
    }

    // 三角形番号が範囲外、または頂点Indexが範囲外ならfalseを返します。
    bool TryGetTriangle(std::size_t triangleIndex, TriangleIndices& outTriangle) const;

private:
    const std::byte* m_pPositions = nullptr;
    std::size_t m_Stride = sizeof(math::Vec3);
    std::size_t m_VertexCount = 0u;
    std::span<const uint32_t> m_Indices{};
};

// 入力Meshの問題を数えた結果です。1つの三角形は、最初に当てはまった1種類だけへ数えます。
struct TriangleMeshInspection
{
    std::size_t TriangleCount = 0u;
    std::size_t OutOfRangeTriangleCount = 0u;
    std::size_t NonFiniteTriangleCount = 0u;
    // 2辺の外積の長さの2乗が1e-12以下の三角形です。接触計算はこれを除外します。
    std::size_t DegenerateTriangleCount = 0u;
    // 3個に満たない末尾のIndex（Indexなしの場合は頂点）の数です。
    std::size_t TrailingElementCount = 0u;

    std::size_t GetUsableTriangleCount() const
    {
        return TriangleCount - OutOfRangeTriangleCount - NonFiniteTriangleCount - DegenerateTriangleCount;
    }
};

TriangleMeshInspection InspectTriangleMesh(const TriangleMeshView& mesh);

} // namespace Raven::ph

#include "Raven/Physics/Collision/Geometry/TriangleMeshView.inl"
