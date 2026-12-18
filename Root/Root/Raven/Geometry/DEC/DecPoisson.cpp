#include "Raven/Geometry/DEC/DecPoisson.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Raven::geometry
{
namespace
{
constexpr std::uint32_t NoUnknown = std::numeric_limits<std::uint32_t>::max();

bool IsAllFinite(std::span<const double> values)
{
    return std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); });
}

std::uint32_t FindRoot(std::vector<std::uint32_t>& parents, std::uint32_t vertex)
{
    while (parents[vertex] != vertex)
    {
        // 経路半減で木を浅く保ちます。
        parents[vertex] = parents[parents[vertex]];
        vertex = parents[vertex];
    }
    return vertex;
}

// DA07: 2 次元（DecComplex2D・DecHodgeStar2D）と 3 次元（DecComplex3D・DecHodgeStar3D）で同じ手順を使うため、
// 複体と star の型を引数にしたテンプレートにしています。使うのは頂点数・辺数・辺の端点（m_Origin・m_Target）と ⋆0・⋆1 だけで、
// 2 次元の計算は DE03 のときと同じ式・同じ順序です。
template<class TComplex, class TStar>
GeometryResult<DecPoissonResult> SolvePoisson(const TComplex& complex, const TStar& star, std::span<const double> source,
                                              std::span<const std::uint32_t> dirichletVertices, std::span<const double> dirichletValues,
                                              const math::IterativeSolveOptions<double>& options)
{
    using Entry = math::SparseMatrix<double>::Entry;
    const std::uint32_t vertexCount = complex.GetVertexCount();
    if (source.size() != vertexCount || star.m_Star0.size() != vertexCount || star.m_Star1.size() != complex.GetEdgeCount() ||
        dirichletValues.size() != dirichletVertices.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    if (IsAllFinite(source) == false || IsAllFinite(dirichletValues) == false || IsAllFinite(star.m_Star0) == false ||
        IsAllFinite(star.m_Star1) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }

    DecPoissonResult result;
    result.m_Solution.assign(vertexCount, 0.0);
    std::vector<bool> isDirichlet(vertexCount, false);
    for (std::size_t index = 0; index < dirichletVertices.size(); ++index)
    {
        const std::uint32_t vertex = dirichletVertices[index];
        if (vertex >= vertexCount)
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, index);
        }
        if (isDirichlet[vertex] == true)
        {
            return MakeGeometryError(GeometryStatus::DuplicateElement, index);
        }
        isDirichlet[vertex] = true;
        result.m_Solution[vertex] = dirichletValues[index];
    }

    // 連結成分ごとに Dirichlet 頂点があるかを調べます。ない成分では系が特異（定数の零空間）になるため失敗にします。
    // Raven/Graph には依存せず（Baseline §1）、辺の端点で Union-Find を組みます。
    std::vector<std::uint32_t> parents(vertexCount);
    std::iota(parents.begin(), parents.end(), 0u);
    for (std::uint32_t edgeIndex = 0; edgeIndex < complex.GetEdgeCount(); ++edgeIndex)
    {
        const auto& edge = complex.GetEdge(EdgeIndex{edgeIndex});
        const std::uint32_t originRoot = FindRoot(parents, edge.m_Origin.m_Value);
        const std::uint32_t targetRoot = FindRoot(parents, edge.m_Target.m_Value);
        if (originRoot != targetRoot)
        {
            parents[std::max(originRoot, targetRoot)] = std::min(originRoot, targetRoot);
        }
    }
    std::vector<bool> hasDirichlet(vertexCount, false);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (isDirichlet[vertex] == true)
        {
            hasDirichlet[FindRoot(parents, vertex)] = true;
        }
    }
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        // 根は成分の最小頂点番号です（小さい根へ合併しているため）。最初に見つかる頂点がその成分の最小番号になります。
        if (hasDirichlet[FindRoot(parents, vertex)] == false)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, FindRoot(parents, vertex));
        }
    }

    // Dirichlet でない頂点に未知数番号を振ります。
    std::vector<std::uint32_t> unknowns(vertexCount, NoUnknown);
    std::uint32_t unknownCount = 0;
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (isDirichlet[vertex] == false)
        {
            unknowns[vertex] = unknownCount;
            ++unknownCount;
        }
    }
    result.m_UnknownCount = unknownCount;
    if (unknownCount == 0)
    {
        result.m_Solve = {math::MatrixFreeStatus::Converged, 0.0, 0};
        return result;
    }

    // L = d0ᵀ ⋆1 d0 の辺ごとの寄与 w·[[1, −1], [−1, 1]] を、未知数どうしは行列へ、Dirichlet 頂点の列は右辺へ移します。
    std::vector<double> rhs(unknownCount, 0.0);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (unknowns[vertex] != NoUnknown)
        {
            rhs[unknowns[vertex]] = star.m_Star0[vertex] * source[vertex];
        }
    }
    std::vector<Entry> entries;
    entries.reserve(static_cast<std::size_t>(complex.GetEdgeCount()) * 4);
    for (std::uint32_t edgeIndex = 0; edgeIndex < complex.GetEdgeCount(); ++edgeIndex)
    {
        const auto& edge = complex.GetEdge(EdgeIndex{edgeIndex});
        const double weight = star.m_Star1[edgeIndex];
        const std::uint32_t origin = edge.m_Origin.m_Value;
        const std::uint32_t target = edge.m_Target.m_Value;
        const std::uint32_t originUnknown = unknowns[origin];
        const std::uint32_t targetUnknown = unknowns[target];
        if (originUnknown != NoUnknown)
        {
            entries.push_back({originUnknown, originUnknown, weight});
            if (targetUnknown != NoUnknown)
            {
                entries.push_back({originUnknown, targetUnknown, -weight});
            }
            else
            {
                rhs[originUnknown] += weight * result.m_Solution[target];
            }
        }
        if (targetUnknown != NoUnknown)
        {
            entries.push_back({targetUnknown, targetUnknown, weight});
            if (originUnknown != NoUnknown)
            {
                entries.push_back({targetUnknown, originUnknown, -weight});
            }
            else
            {
                rhs[targetUnknown] += weight * result.m_Solution[origin];
            }
        }
    }
    auto matrix = math::SparseMatrix<double>::FromCOO(unknownCount, unknownCount, entries);
    std::vector<double> diagonal(unknownCount);
    if (matrix.has_value() == false || matrix->GetDiagonal(diagonal) == false)
    {
        // ⋆1 と右辺の非有限値は上で除いているため、加算のオーバーフロー以外では起きません。
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    // 正定値な系の対角は正です。正でない対角は SPD でないことを意味し、Jacobi を作れないので失敗として返します
    // （成分の検査を通った入力では起きない想定です）。
    const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    if (jacobi.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    std::vector<double> solution(unknownCount, 0.0);
    result.m_Solve = math::SolveMatrixFreePCG<double>(*matrix, rhs, solution, *jacobi, options);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (unknowns[vertex] != NoUnknown)
        {
            result.m_Solution[vertex] = solution[unknowns[vertex]];
        }
    }
    return result;
}
}

GeometryResult<DecPoissonResult> SolveDecDirichletPoisson(const DecComplex2D& complex, const DecHodgeStar2D& star,
                                                          std::span<const double> source,
                                                          std::span<const std::uint32_t> dirichletVertices,
                                                          std::span<const double> dirichletValues,
                                                          const math::IterativeSolveOptions<double>& options)
{
    return SolvePoisson(complex, star, source, dirichletVertices, dirichletValues, options);
}

GeometryResult<DecPoissonResult> SolveDecDirichletPoisson(const DecComplex3D& complex, const DecHodgeStar3D& star,
                                                          std::span<const double> source,
                                                          std::span<const std::uint32_t> dirichletVertices,
                                                          std::span<const double> dirichletValues,
                                                          const math::IterativeSolveOptions<double>& options)
{
    return SolvePoisson(complex, star, source, dirichletVertices, dirichletValues, options);
}
}
