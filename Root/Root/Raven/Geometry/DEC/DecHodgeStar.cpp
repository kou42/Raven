#include "Raven/Geometry/DEC/DecHodgeStar.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace Raven::geometry
{
namespace
{
using MathDVec3 = math::DVec3;

double Length(const MathDVec3& v)
{
    // DifferentialTriangleMesh と同じく hypot で長さを測り、成分が大きい場合の途中のオーバーフローを避けます。
    return std::hypot(v.x, v.y, v.z);
}

// ⋆0 の双対面積の取り方です。⋆1・⋆2 はどちらでも同じ計算です。
enum class DualVertexArea
{
    // 面積 / 3（DE02、DifferentialTriangleMesh の集中質量と同じ）。
    Barycentric,
    // 外心で分けた符号付き Voronoi 面積（DA01）。
    Circumcentric
};

// ⋆1 の双対辺の取り方です。⋆0・⋆2 はどちらでも同じ計算です。
enum class DualEdgeLength
{
    // 外心を結ぶ双対辺（(cot α + cot β) / 2。DE02、DA01）。
    Circumcentric,
    // 面の重心と辺の中点を結ぶ折れ線（DA02）。
    Barycentric
};

// BuildCircumcentricHodgeStar の診断のうち、面ごとの計算の途中でしか分からないもの（鈍角の面）です。
struct FaceDiagnostics
{
    std::uint32_t m_ObtuseFaceCount = 0;
    FaceIndex m_FirstObtuseFace;
};

// BuildDiagonalHodgeStar、BuildCircumcentricHodgeStar、BuildBarycentricHodgeStar の共通実装です。失敗判定と、
// 構成ごとに共通の ⋆ を 1 か所にまとめ、同じ ⋆ が同じ演算順（ビット一致）になることを保証します。
GeometryResult<DecHodgeStar2D> BuildStar(const DecComplex2D& complex, std::span<const MathDVec3> positions,
                                         DualVertexArea dualVertexArea, DualEdgeLength dualEdgeLength,
                                         FaceDiagnostics& diagnostics)
{
    if (positions.size() != complex.GetVertexCount())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    for (std::size_t vertex = 0; vertex < positions.size(); ++vertex)
    {
        const MathDVec3& p = positions[vertex];
        if (std::isfinite(p.x) == false || std::isfinite(p.y) == false || std::isfinite(p.z) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, vertex);
        }
    }

    DecHodgeStar2D star;
    star.m_Star0.assign(complex.GetVertexCount(), 0.0);
    star.m_Star1.assign(complex.GetEdgeCount(), 0.0);
    star.m_Star2.assign(complex.GetFaceCount(), 0.0);
    const auto offsets = complex.GetD1().GetRowOffsets();
    const auto columns = complex.GetD1().GetColumnIndices();
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        // d1 の行が面の 3 辺です（列番号順。周回の順序は使わず、各辺とその対頂点の組だけを使います）。
        if (offsets[face + 1] - offsets[face] != 3)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, face);
        }
        std::array<EdgeIndex, 3> edges;
        std::array<std::uint32_t, 3> vertices{};
        std::size_t vertexCount = 0;
        for (std::size_t local = 0; local < 3; ++local)
        {
            edges[local] = EdgeIndex{static_cast<std::uint32_t>(columns[offsets[face] + local])};
            const DecEdge& edge = complex.GetEdge(edges[local]);
            for (const std::uint32_t vertex : {edge.m_Origin.m_Value, edge.m_Target.m_Value})
            {
                if (std::find(vertices.begin(), vertices.begin() + vertexCount, vertex) == vertices.begin() + vertexCount)
                {
                    vertices[vertexCount] = vertex;
                    ++vertexCount;
                }
            }
        }

        // 面積と cot は DifferentialTriangleMesh::Build と同じく最長辺 scale で正規化してから計算します。
        // 座標の大きさに依存せず退化を判定し、細い三角形から巨大な cot が生じるのを防ぐためです。
        const MathDVec3 a = positions[vertices[1]] - positions[vertices[0]];
        const MathDVec3 b = positions[vertices[2]] - positions[vertices[0]];
        const double scale = std::max({Length(a), Length(b), Length(b - a)});
        if (std::isfinite(scale) == false || scale == 0.0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, face);
        }
        const double normalLength = Length(MathDVec3::Cross(a / scale, b / scale));
        if (normalLength <= 8.0 * std::numeric_limits<double>::epsilon())
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, face);
        }
        const double area = ((normalLength * 0.5) * scale) * scale;
        if (std::isfinite(area) == false || area / 3.0 <= 0.0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, face);
        }
        star.m_Star2[face] = 1.0 / area;
        if (dualVertexArea == DualVertexArea::Barycentric)
        {
            for (const std::uint32_t vertex : vertices)
            {
                star.m_Star0[vertex] += area / 3.0;
            }
        }
        // 各頂点（vertices の並び）での角の cot。circumcentric の ⋆0 と鈍角の判定に使います。
        std::array<double, 3> cotAtVertex{};
        for (const EdgeIndex edgeIndex : edges)
        {
            const DecEdge& edge = complex.GetEdge(edgeIndex);
            const auto opposite = *std::find_if(vertices.begin(), vertices.end(), [&](std::uint32_t vertex)
            {
                return vertex != edge.m_Origin.m_Value && vertex != edge.m_Target.m_Value;
            });
            const MathDVec3 toOrigin = (positions[edge.m_Origin.m_Value] - positions[opposite]) / scale;
            const MathDVec3 toTarget = (positions[edge.m_Target.m_Value] - positions[opposite]) / scale;
            // cot θ = (u·v) / |u×v|。|u×v| は面内のどの角でも同じ normalLength です。
            const double cot = MathDVec3::Dot(toOrigin, toTarget) / normalLength;
            if (dualEdgeLength == DualEdgeLength::Circumcentric)
            {
                star.m_Star1[edgeIndex.m_Value] += cot * 0.5;
            }
            else
            {
                // 対頂点を原点にすると、面の重心は (origin + target) / 3、辺の中点は (origin + target) / 2 なので、
                // 双対辺のこの面の部分の長さは |toOrigin + toTarget| / 6 です。辺長 |toTarget − toOrigin| との比は
                // scale によらないので、正規化した座標のまま割ります。面が退化していない（上で確認済み）ので辺長は正です。
                star.m_Star1[edgeIndex.m_Value] += (Length(toOrigin + toTarget) / 6.0) / Length(toTarget - toOrigin);
            }
            cotAtVertex[static_cast<std::size_t>(std::find(vertices.begin(), vertices.end(), opposite) - vertices.begin())] = cot;
        }
        if (dualVertexArea == DualVertexArea::Circumcentric)
        {
            // 外心で三角形を 3 つに分けた領域のうち頂点 v のもの: 辺 vp について (|vp|/2)·(|vp|/2)·cot∠q / 2 を、
            // 辺 vq についても同様に足した (|vp|²·cot∠q + |vq|²·cot∠p) / 8。cot が負なら外心が辺 vp の外側にあり、
            // 符号付きの面積として引かれます。長さは最長辺 scale で正規化して計算し、最後に scale² を掛けます。
            for (std::size_t local = 0; local < 3; ++local)
            {
                const std::size_t p = (local + 1) % 3;
                const std::size_t q = (local + 2) % 3;
                const MathDVec3 toP = (positions[vertices[p]] - positions[vertices[local]]) / scale;
                const MathDVec3 toQ = (positions[vertices[q]] - positions[vertices[local]]) / scale;
                const double normalized = (MathDVec3::Dot(toP, toP) * cotAtVertex[q] + MathDVec3::Dot(toQ, toQ) * cotAtVertex[p]) / 8.0;
                star.m_Star0[vertices[local]] += (normalized * scale) * scale;
            }
        }
        if (cotAtVertex[0] < 0.0 || cotAtVertex[1] < 0.0 || cotAtVertex[2] < 0.0)
        {
            if (diagnostics.m_ObtuseFaceCount == 0)
            {
                diagnostics.m_FirstObtuseFace = FaceIndex{face};
            }
            ++diagnostics.m_ObtuseFaceCount;
        }
    }

    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        if (star.m_Star1[edge] <= 0.0)
        {
            if (star.m_NonPositiveStar1Count == 0)
            {
                star.m_FirstNonPositiveStar1 = EdgeIndex{edge};
            }
            ++star.m_NonPositiveStar1Count;
        }
    }
    return star;
}
}

GeometryResult<DecHodgeStar2D> BuildDiagonalHodgeStar(const DecComplex2D& complex, std::span<const MathDVec3> positions)
{
    FaceDiagnostics unused;
    return BuildStar(complex, positions, DualVertexArea::Barycentric, DualEdgeLength::Circumcentric, unused);
}

GeometryResult<DecHodgeStar2D> BuildBarycentricHodgeStar(const DecComplex2D& complex, std::span<const MathDVec3> positions)
{
    FaceDiagnostics unused;
    return BuildStar(complex, positions, DualVertexArea::Barycentric, DualEdgeLength::Barycentric, unused);
}

GeometryResult<DecCircumcentricHodgeStar2D> BuildCircumcentricHodgeStar(const DecComplex2D& complex,
                                                                        std::span<const MathDVec3> positions)
{
    FaceDiagnostics diagnostics;
    auto star = BuildStar(complex, positions, DualVertexArea::Circumcentric, DualEdgeLength::Circumcentric, diagnostics);
    if (star.HasValue() == false)
    {
        return MakeGeometryError(star.GetError());
    }
    DecCircumcentricHodgeStar2D result;
    result.m_Star = std::move(*star);
    result.m_ObtuseFaceCount = diagnostics.m_ObtuseFaceCount;
    result.m_FirstObtuseFace = diagnostics.m_FirstObtuseFace;
    for (std::uint32_t vertex = 0; vertex < complex.GetVertexCount(); ++vertex)
    {
        if (result.m_Star.m_Star0[vertex] <= 0.0)
        {
            if (result.m_NonPositiveStar0Count == 0)
            {
                result.m_FirstNonPositiveStar0 = VertexIndex{vertex};
            }
            ++result.m_NonPositiveStar0Count;
        }
    }
    return result;
}

GeometryResult<math::SparseMatrix<double>> BuildDecLaplacian0(const DecComplex2D& complex, const DecHodgeStar2D& star)
{
    using Entry = math::SparseMatrix<double>::Entry;
    if (star.m_Star1.size() != complex.GetEdgeCount())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    // d0 の行 e は (origin −1, target +1) なので、d0ᵀ diag(⋆1) d0 の寄与は辺ごとの 2×2 ブロック w·[[1, −1], [−1, 1]] です。
    // 行列積を作らずにこの形で直接組み立てます。
    std::vector<Entry> entries;
    entries.reserve(static_cast<std::size_t>(complex.GetEdgeCount()) * 4);
    for (std::uint32_t edgeIndex = 0; edgeIndex < complex.GetEdgeCount(); ++edgeIndex)
    {
        const DecEdge& edge = complex.GetEdge(EdgeIndex{edgeIndex});
        const double weight = star.m_Star1[edgeIndex];
        entries.push_back({edge.m_Origin.m_Value, edge.m_Origin.m_Value, weight});
        entries.push_back({edge.m_Target.m_Value, edge.m_Target.m_Value, weight});
        entries.push_back({edge.m_Origin.m_Value, edge.m_Target.m_Value, -weight});
        entries.push_back({edge.m_Target.m_Value, edge.m_Origin.m_Value, -weight});
    }
    auto laplacian = math::SparseMatrix<double>::FromCOO(complex.GetVertexCount(), complex.GetVertexCount(), entries);
    if (laplacian.has_value() == false)
    {
        // 非有限の ⋆1 が渡された場合です（BuildDiagonalHodgeStar の結果では起きません）。
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    return std::move(*laplacian);
}
}
