#include "Raven/Geometry/DEC/DecWhitneyMass.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace Raven::geometry
{
namespace
{
using MathDVec3 = math::DVec3;
using Entry = math::SparseMatrix<double>::Entry;

double Length(const MathDVec3& v)
{
    // DecHodgeStar.cpp・DifferentialTriangleMesh と同じく hypot で長さを測ります。
    return std::hypot(v.x, v.y, v.z);
}
}

GeometryResult<DecWhitneyMass2D> BuildWhitneyMass(const DecComplex2D& complex, std::span<const MathDVec3> positions)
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

    std::vector<Entry> mass0Entries;
    std::vector<Entry> mass1Entries;
    mass0Entries.reserve(static_cast<std::size_t>(complex.GetFaceCount()) * 9);
    mass1Entries.reserve(static_cast<std::size_t>(complex.GetFaceCount()) * 9);
    const auto offsets = complex.GetD1().GetRowOffsets();
    const auto columns = complex.GetD1().GetColumnIndices();
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        // 面の 3 辺は d1 の行から取ります（DecHodgeStar.cpp と同じ）。頂点は辺に現れた順に 3 つ集めます。
        if (offsets[face + 1] - offsets[face] != 3)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, face);
        }
        std::array<std::uint32_t, 3> edges{};
        std::array<std::uint32_t, 3> vertices{};
        std::size_t vertexCount = 0;
        for (std::size_t local = 0; local < 3; ++local)
        {
            edges[local] = static_cast<std::uint32_t>(columns[offsets[face] + local]);
            const DecEdge& edge = complex.GetEdge(EdgeIndex{edges[local]});
            for (const std::uint32_t vertex : {edge.m_Origin.m_Value, edge.m_Target.m_Value})
            {
                if (std::find(vertices.begin(), vertices.begin() + vertexCount, vertex) == vertices.begin() + vertexCount)
                {
                    vertices[vertexCount] = vertex;
                    ++vertexCount;
                }
            }
        }
        auto localIndex = [&](std::uint32_t vertex)
        {
            return static_cast<std::size_t>(std::find(vertices.begin(), vertices.end(), vertex) - vertices.begin());
        };

        // 退化判定は BuildDiagonalHodgeStar・DifferentialTriangleMesh::Build と同じ式です（最長辺 scale で正規化した外積の長さ ≤ 8ε）。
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
        // 正規化した座標（最長辺 = 1）での面積。M1 は無次元なので正規化した座標のまま計算でき、M0 だけ scale² を掛けます。
        const double normalizedArea = normalLength * 0.5;
        const double area = (normalizedArea * scale) * scale;
        if (std::isfinite(area) == false || area / 12.0 <= 0.0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, face);
        }

        // G[p][q] = ∇λ_p · ∇λ_q（正規化した座標）。p ≠ q では −cot(残りの頂点の角) / (2·面積)、p = q では
        // |対辺|² / (4·面積²)（三角形内で一定）。
        std::array<std::array<double, 3>, 3> gradientDot{};
        for (std::size_t p = 0; p < 3; ++p)
        {
            const std::size_t q = (p + 1) % 3;
            const std::size_t r = (p + 2) % 3;
            const MathDVec3 toQ = (positions[vertices[q]] - positions[vertices[p]]) / scale;
            const MathDVec3 toR = (positions[vertices[r]] - positions[vertices[p]]) / scale;
            const double cot = MathDVec3::Dot(toQ, toR) / normalLength;
            gradientDot[q][r] = -cot / (2.0 * normalizedArea);
            gradientDot[r][q] = gradientDot[q][r];
            const MathDVec3 opposite = toR - toQ;
            gradientDot[p][p] = MathDVec3::Dot(opposite, opposite) / (4.0 * normalizedArea * normalizedArea);
        }
        // I[p][q] = ∫ λ_p λ_q（正規化した座標）= 面積·(1 + δ_pq) / 12。
        auto integral = [&](std::size_t p, std::size_t q)
        {
            return (p == q ? 2.0 : 1.0) * normalizedArea / 12.0;
        };

        for (std::size_t p = 0; p < 3; ++p)
        {
            for (std::size_t q = 0; q < 3; ++q)
            {
                mass0Entries.push_back({vertices[p], vertices[q], (p == q ? 2.0 : 1.0) * area / 12.0});
            }
        }
        for (std::size_t e = 0; e < 3; ++e)
        {
            const DecEdge& edgeE = complex.GetEdge(EdgeIndex{edges[e]});
            const std::size_t i = localIndex(edgeE.m_Origin.m_Value);
            const std::size_t j = localIndex(edgeE.m_Target.m_Value);
            // 対称な行列なので f ≥ e だけを計算し、(e, f) と (f, e) に同じ値を入れます（演算順の違いで非対称にならないように）。
            for (std::size_t f = e; f < 3; ++f)
            {
                const DecEdge& edgeF = complex.GetEdge(EdgeIndex{edges[f]});
                const std::size_t k = localIndex(edgeF.m_Origin.m_Value);
                const std::size_t l = localIndex(edgeF.m_Target.m_Value);
                // ∫ (λ_i ∇λ_j − λ_j ∇λ_i) · (λ_k ∇λ_l − λ_l ∇λ_k) を 4 項に展開した値です。
                const double value = gradientDot[j][l] * integral(i, k) - gradientDot[j][k] * integral(i, l) -
                                     gradientDot[i][l] * integral(j, k) + gradientDot[i][k] * integral(j, l);
                mass1Entries.push_back({edges[e], edges[f], value});
                if (f != e)
                {
                    mass1Entries.push_back({edges[f], edges[e], value});
                }
            }
        }
    }

    auto mass0 = math::SparseMatrix<double>::FromCOO(complex.GetVertexCount(), complex.GetVertexCount(), mass0Entries);
    auto mass1 = math::SparseMatrix<double>::FromCOO(complex.GetEdgeCount(), complex.GetEdgeCount(), mass1Entries);
    if (mass0.has_value() == false || mass1.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    return DecWhitneyMass2D{std::move(*mass0), std::move(*mass1)};
}
}
