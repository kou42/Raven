#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include <array>
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG01: 面（多角形）の頂点添字の列です。三角形・四角形・一般の多角形を同じ形式で扱います。
//
// 格納形式（CSR）: 面 f の頂点は m_Indices[m_FaceStarts[f]] 〜 m_Indices[m_FaceStarts[f + 1] - 1] です。
// m_FaceStarts は面数 + 1 個で、先頭は 0、末尾は m_Indices.size() です（面が 0 個なら {0} だけ）。
// 頂点の並びは面の向きを表し、右手系で反時計回り（法線方向から見て）を表向きとします。
// 頂点ごとの std::vector を持たないのは、大きなメッシュで面ごとの動的確保を避けるためです。
namespace Raven::geometry
{
struct PolygonList
{
    std::vector<std::uint32_t> m_Indices;
    std::vector<std::uint32_t> m_FaceStarts{0};

    [[nodiscard]] std::uint32_t GetFaceCount() const;
    [[nodiscard]] std::span<const std::uint32_t> GetFace(std::uint32_t face) const;

    // 面を末尾に追加します。検証はしません（ValidatePolygonList で行います）。
    void AddFace(std::span<const std::uint32_t> vertices);

    [[nodiscard]] static PolygonList FromTriangles(std::span<const std::array<std::uint32_t, 3>> triangles);
};

// 面の列が vertexCount 個の頂点に対して整合しているか検証します。失敗時の m_Element は次のとおりです。
// - InvalidArgument: m_FaceStarts が空・先頭が 0 でない・単調非減少でない・末尾が m_Indices.size() と一致しない（m_Element は m_FaceStarts の添字）。
// - DegenerateElement: 頂点数 3 未満の面、または同じ頂点を 2 回以上含む面（m_Element は面番号）。
// - IndexOutOfRange: vertexCount 以上の頂点添字（m_Element は m_Indices の添字）。
// - CapacityExceeded: 面数・添字数・vertexCount が Index の上限以上。
// 面同士の関係（非多様体・向き）は検査しません。それは TopologyValidation.h の役割です。
[[nodiscard]] GeometryResult<void> ValidatePolygonList(const PolygonList& polygons, std::uint32_t vertexCount);
}
