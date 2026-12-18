#include "Raven/Geometry/DEC/DecHodgeLaplacian.h"
#include <cmath>
#include <optional>
#include <vector>

namespace Raven::geometry
{
namespace
{
using Entry = math::SparseMatrix<double>::Entry;

// 逆数を取る ⋆ の指定です。δ1 は ⋆0、δ2 は ⋆1、Δ1 は両方を使います。
struct InverseRequirement
{
    bool m_NeedsStar0Inverse = false;
    bool m_NeedsStar1Inverse = false;
};

// 長さ → 非有限 → ⋆1 ≤ 0 → ⋆0 ≤ 0 の順に検査し、最初の失敗を返します（なければ nullopt）。
std::optional<GeometryFailure> Validate(const DecComplex2D& complex, const DecHodgeStar2D& star, InverseRequirement requirement)
{
    if (star.m_Star0.size() != complex.GetVertexCount() || star.m_Star1.size() != complex.GetEdgeCount() ||
        star.m_Star2.size() != complex.GetFaceCount())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    for (const std::vector<double>* values : {&star.m_Star0, &star.m_Star1, &star.m_Star2})
    {
        for (const double value : *values)
        {
            if (std::isfinite(value) == false)
            {
                return MakeGeometryError(GeometryStatus::NonFiniteInput);
            }
        }
    }
    if (requirement.m_NeedsStar1Inverse == true)
    {
        for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
        {
            if (star.m_Star1[edge] <= 0.0)
            {
                return MakeGeometryError(GeometryStatus::DegenerateElement, edge);
            }
        }
    }
    if (requirement.m_NeedsStar0Inverse == true)
    {
        // 辺を持たない孤立頂点は d0ᵀ の行が空で ⋆0 の逆数を使わないため、辺を持つ頂点だけを検査します。
        std::vector<bool> hasEdge(complex.GetVertexCount(), false);
        for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
        {
            const DecEdge& decEdge = complex.GetEdge(EdgeIndex{edge});
            hasEdge[decEdge.m_Origin.m_Value] = true;
            hasEdge[decEdge.m_Target.m_Value] = true;
        }
        for (std::uint32_t vertex = 0; vertex < complex.GetVertexCount(); ++vertex)
        {
            if (hasEdge[vertex] == true && star.m_Star0[vertex] <= 0.0)
            {
                return MakeGeometryError(GeometryStatus::InvalidArgument, vertex);
            }
        }
    }
    return std::nullopt;
}

GeometryResult<math::SparseMatrix<double>> FromEntries(std::size_t rows, std::size_t columns, const std::vector<Entry>& entries)
{
    auto matrix = math::SparseMatrix<double>::FromCOO(rows, columns, entries);
    if (matrix.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    return std::move(*matrix);
}
}

GeometryResult<math::SparseMatrix<double>> BuildCodifferential1(const DecComplex2D& complex, const DecHodgeStar2D& star)
{
    if (auto failure = Validate(complex, star, {true, false}); failure.has_value() == true)
    {
        return std::move(*failure);
    }
    // δ1[v, e] = d0[e, v]·⋆1_e / ⋆0_v。d0 の行 e は (origin −1, target +1) です。
    std::vector<Entry> entries;
    entries.reserve(static_cast<std::size_t>(complex.GetEdgeCount()) * 2);
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const DecEdge& decEdge = complex.GetEdge(EdgeIndex{edge});
        const double weight = star.m_Star1[edge];
        entries.push_back({decEdge.m_Origin.m_Value, edge, -weight / star.m_Star0[decEdge.m_Origin.m_Value]});
        entries.push_back({decEdge.m_Target.m_Value, edge, weight / star.m_Star0[decEdge.m_Target.m_Value]});
    }
    return FromEntries(complex.GetVertexCount(), complex.GetEdgeCount(), entries);
}

GeometryResult<math::SparseMatrix<double>> BuildCodifferential2(const DecComplex2D& complex, const DecHodgeStar2D& star)
{
    if (auto failure = Validate(complex, star, {false, true}); failure.has_value() == true)
    {
        return std::move(*failure);
    }
    // δ2[e, f] = d1[f, e]·⋆2_f / ⋆1_e。
    const auto offsets = complex.GetD1().GetRowOffsets();
    const auto columns = complex.GetD1().GetColumnIndices();
    const auto values = complex.GetD1().GetValues();
    std::vector<Entry> entries;
    entries.reserve(values.size());
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        for (std::size_t k = offsets[face]; k < offsets[face + 1]; ++k)
        {
            entries.push_back({columns[k], face, values[k] * star.m_Star2[face] / star.m_Star1[columns[k]]});
        }
    }
    return FromEntries(complex.GetEdgeCount(), complex.GetFaceCount(), entries);
}

GeometryResult<DecHodgeLaplacian1> BuildHodgeLaplacian1(const DecComplex2D& complex, const DecHodgeStar2D& star)
{
    if (auto failure = Validate(complex, star, {true, true}); failure.has_value() == true)
    {
        return std::move(*failure);
    }
    // 弱形式 W = ⋆1 Δ1 = ⋆1 d0 ⋆0⁻¹ d0ᵀ ⋆1 + d1ᵀ ⋆2 d1 を、頂点ごと・面ごとの寄与として直接組み立てます（行列積を作りません）。
    // (e, f) と (f, e) の成分は同じ式・同じ順序で足されるので、W は厳密に対称です。
    // - 頂点 v に接する辺 e、f の組: d0[e, v]·d0[f, v]·(⋆1_e·⋆1_f) / ⋆0_v
    // - 面 F の辺 e、g の組: d1[F, e]·d1[F, g]·⋆2_F
    std::vector<std::vector<std::uint32_t>> incident(complex.GetVertexCount());
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const DecEdge& decEdge = complex.GetEdge(EdgeIndex{edge});
        incident[decEdge.m_Origin.m_Value].push_back(edge);
        incident[decEdge.m_Target.m_Value].push_back(edge);
    }
    auto sign = [&](std::uint32_t edge, std::uint32_t vertex)
    {
        return complex.GetEdge(EdgeIndex{edge}).m_Target.m_Value == vertex ? 1.0 : -1.0;
    };
    std::vector<Entry> entries;
    for (std::uint32_t vertex = 0; vertex < complex.GetVertexCount(); ++vertex)
    {
        for (const std::uint32_t e : incident[vertex])
        {
            for (const std::uint32_t f : incident[vertex])
            {
                const double value = (sign(e, vertex) * sign(f, vertex)) * ((star.m_Star1[e] * star.m_Star1[f]) / star.m_Star0[vertex]);
                entries.push_back({e, f, value});
            }
        }
    }
    const auto offsets = complex.GetD1().GetRowOffsets();
    const auto columns = complex.GetD1().GetColumnIndices();
    const auto values = complex.GetD1().GetValues();
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        for (std::size_t a = offsets[face]; a < offsets[face + 1]; ++a)
        {
            for (std::size_t b = offsets[face]; b < offsets[face + 1]; ++b)
            {
                entries.push_back({columns[a], columns[b], (values[a] * values[b]) * star.m_Star2[face]});
            }
        }
    }
    auto weak = FromEntries(complex.GetEdgeCount(), complex.GetEdgeCount(), entries);
    if (weak.HasValue() == false)
    {
        return MakeGeometryError(weak.GetError());
    }

    // Δ1 = ⋆1⁻¹ W（行 e を ⋆1_e で割る）。
    const auto weakOffsets = weak->GetRowOffsets();
    const auto weakColumns = weak->GetColumnIndices();
    const auto weakValues = weak->GetValues();
    std::vector<Entry> laplacianEntries;
    laplacianEntries.reserve(weakValues.size());
    for (std::size_t row = 0; row + 1 < weakOffsets.size(); ++row)
    {
        for (std::size_t k = weakOffsets[row]; k < weakOffsets[row + 1]; ++k)
        {
            laplacianEntries.push_back({row, weakColumns[k], weakValues[k] / star.m_Star1[row]});
        }
    }
    auto laplacian = FromEntries(complex.GetEdgeCount(), complex.GetEdgeCount(), laplacianEntries);
    if (laplacian.HasValue() == false)
    {
        return MakeGeometryError(laplacian.GetError());
    }
    return DecHodgeLaplacian1{std::move(*laplacian), std::move(*weak)};
}
}
