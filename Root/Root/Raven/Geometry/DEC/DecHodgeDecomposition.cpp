#include "Raven/Geometry/DEC/DecHodgeDecomposition.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace Raven::geometry
{
namespace
{
using Entry = math::SparseMatrix<double>::Entry;

constexpr std::uint32_t NoUnknown = std::numeric_limits<std::uint32_t>::max();

bool IsAllFinite(std::span<const double> values)
{
    return std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); });
}

std::uint32_t FindRoot(std::vector<std::uint32_t>& parents, std::uint32_t element)
{
    while (parents[element] != element)
    {
        // 経路半減で木を浅く保ちます（DecPoisson.cpp と同じ Union-Find）。
        parents[element] = parents[parents[element]];
        element = parents[element];
    }
    return element;
}

void Unite(std::vector<std::uint32_t>& parents, std::uint32_t first, std::uint32_t second)
{
    const std::uint32_t firstRoot = FindRoot(parents, first);
    const std::uint32_t secondRoot = FindRoot(parents, second);
    if (firstRoot != secondRoot)
    {
        parents[std::max(firstRoot, secondRoot)] = std::min(firstRoot, secondRoot);
    }
}

// 対称半正定値で零空間が「成分ごとの定数」の系 A x = b を、Jacobi 前処理付き CG で解きます。
// - component[i]: 未知数 i の成分番号。isSingular[c] が true の成分は A の零空間に定数を持ちます。
// - 特異な成分では、b を成分ごとに和 0 へ射影してから解きます。射影前の b も理論上は和 0 ですが（d0ᵀ・d1 の列和が 0）、
//   丸め誤差で残る零空間方向の成分は CG で解けない残差になるため、ここで除きます。
// 零空間を除かない系に CG を使うのは、開始時の計測（Roadmap §18）で、整合した右辺なら収束し、
// 1 つの未知数を固定した系より反復が少なかったためです。
struct SemidefiniteSolve
{
    std::vector<double> m_Solution;
    math::MatrixFreeResult<double> m_Result;
};

std::optional<SemidefiniteSolve> SolveSemidefinite(std::span<const Entry> entries, std::vector<double> rhs,
                                                   std::span<const std::uint32_t> component, const std::vector<bool>& isSingular,
                                                   std::size_t componentCount, const math::IterativeSolveOptions<double>& options)
{
    const std::size_t size = rhs.size();
    SemidefiniteSolve solve;
    solve.m_Solution.assign(size, 0.0);
    if (size == 0)
    {
        solve.m_Result = {math::MatrixFreeStatus::Converged, 0.0, 0};
        return solve;
    }
    std::vector<double> sums(componentCount, 0.0);
    std::vector<std::size_t> counts(componentCount, 0);
    for (std::size_t index = 0; index < size; ++index)
    {
        sums[component[index]] += rhs[index];
        ++counts[component[index]];
    }
    for (std::size_t index = 0; index < size; ++index)
    {
        if (isSingular[component[index]] == true)
        {
            rhs[index] -= sums[component[index]] / static_cast<double>(counts[component[index]]);
        }
    }
    auto matrix = math::SparseMatrix<double>::FromCOO(size, size, entries);
    if (matrix.has_value() == false)
    {
        return std::nullopt;
    }
    std::vector<double> diagonal(size);
    if (matrix->GetDiagonal(diagonal) == false)
    {
        return std::nullopt;
    }
    // ⋆1 > 0 を検査済みなので、各未知数の対角（接する辺の ⋆1、または接する辺の 1/⋆1 の和）は正です。
    const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    if (jacobi.has_value() == false)
    {
        return std::nullopt;
    }
    solve.m_Result = math::SolveMatrixFreePCG<double>(*matrix, rhs, solve.m_Solution, *jacobi, options);
    return solve;
}
}

GeometryResult<DecHodgeDecompositionResult> ComputeDecHodgeDecomposition(const DecComplex2D& complex, const DecHodgeStar2D& star,
                                                                         std::span<const double> oneForm,
                                                                         const math::IterativeSolveOptions<double>& options)
{
    const std::uint32_t vertexCount = complex.GetVertexCount();
    const std::uint32_t edgeCount = complex.GetEdgeCount();
    const std::uint32_t faceCount = complex.GetFaceCount();
    if (oneForm.size() != edgeCount || star.m_Star1.size() != edgeCount || star.m_Star2.size() != faceCount)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    if (IsAllFinite(oneForm) == false || IsAllFinite(star.m_Star1) == false || IsAllFinite(star.m_Star2) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    for (std::uint32_t edge = 0; edge < edgeCount; ++edge)
    {
        if (star.m_Star1[edge] <= 0.0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, edge);
        }
    }
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        if (star.m_Star2[face] <= 0.0)
        {
            return MakeGeometryError(GeometryStatus::InvalidArgument, face);
        }
    }

    DecHodgeDecompositionResult result;

    // --- exact 成分: d0ᵀ ⋆1 d0 α = d0ᵀ ⋆1 ω（辺を持つ頂点だけを未知数にします。孤立頂点は対角が 0 で Jacobi を作れないため）。
    std::vector<std::uint32_t> vertexParents(vertexCount);
    std::iota(vertexParents.begin(), vertexParents.end(), 0u);
    std::vector<std::uint32_t> vertexUnknowns(vertexCount, NoUnknown);
    for (std::uint32_t edge = 0; edge < edgeCount; ++edge)
    {
        const DecEdge& decEdge = complex.GetEdge(EdgeIndex{edge});
        Unite(vertexParents, decEdge.m_Origin.m_Value, decEdge.m_Target.m_Value);
        vertexUnknowns[decEdge.m_Origin.m_Value] = 0;
        vertexUnknowns[decEdge.m_Target.m_Value] = 0;
    }
    std::uint32_t vertexUnknownCount = 0;
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (vertexUnknowns[vertex] != NoUnknown)
        {
            vertexUnknowns[vertex] = vertexUnknownCount;
            ++vertexUnknownCount;
        }
    }
    // 成分番号は根の頂点番号です。頂点の成分はすべて特異です（d0ᵀ ⋆1 d0 は成分ごとの定数を零空間に持つ）。
    std::vector<std::uint32_t> vertexComponents(vertexUnknownCount);
    std::vector<double> exactRhs(vertexUnknownCount, 0.0);
    std::vector<Entry> exactEntries;
    exactEntries.reserve(static_cast<std::size_t>(edgeCount) * 4);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        if (vertexUnknowns[vertex] != NoUnknown)
        {
            vertexComponents[vertexUnknowns[vertex]] = FindRoot(vertexParents, vertex);
        }
    }
    for (std::uint32_t edge = 0; edge < edgeCount; ++edge)
    {
        const DecEdge& decEdge = complex.GetEdge(EdgeIndex{edge});
        const std::uint32_t origin = vertexUnknowns[decEdge.m_Origin.m_Value];
        const std::uint32_t target = vertexUnknowns[decEdge.m_Target.m_Value];
        const double weight = star.m_Star1[edge];
        // d0 の行 e は (origin −1, target +1) なので、d0ᵀ ⋆1 ω は origin に −⋆1ω、target に +⋆1ω を足します。
        exactRhs[origin] -= weight * oneForm[edge];
        exactRhs[target] += weight * oneForm[edge];
        exactEntries.push_back({origin, origin, weight});
        exactEntries.push_back({target, target, weight});
        exactEntries.push_back({origin, target, -weight});
        exactEntries.push_back({target, origin, -weight});
    }
    const std::vector<bool> vertexSingular(vertexCount, true);
    auto exactSolve = SolveSemidefinite(exactEntries, std::move(exactRhs), vertexComponents, vertexSingular, vertexCount, options);
    if (exactSolve.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    result.m_ExactSolve = exactSolve->m_Result;
    // α を成分ごとに和 0 へ正規化します（零空間の定数は d0 α を変えないため、結果を一意にする目的です）。
    result.m_ExactPotential.assign(vertexCount, 0.0);
    {
        std::vector<double> sums(vertexCount, 0.0);
        std::vector<std::size_t> counts(vertexCount, 0);
        for (std::uint32_t index = 0; index < vertexUnknownCount; ++index)
        {
            sums[vertexComponents[index]] += exactSolve->m_Solution[index];
            ++counts[vertexComponents[index]];
        }
        for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
        {
            const std::uint32_t unknown = vertexUnknowns[vertex];
            if (unknown != NoUnknown)
            {
                const std::uint32_t component = vertexComponents[unknown];
                result.m_ExactPotential[vertex] = exactSolve->m_Solution[unknown] - sums[component] / static_cast<double>(counts[component]);
            }
        }
    }
    result.m_Exact.assign(edgeCount, 0.0);
    if (complex.GetD0().Apply(result.m_ExactPotential, result.m_Exact) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }

    // --- coexact 成分: d1 ⋆1⁻¹ d1ᵀ γ = d1 ω、β = γ / ⋆2。
    // 面の成分は内部辺（面を 2 枚持つ辺）でつなぎ、境界辺を持たない成分だけが特異です（d1ᵀ の列和が 0 になるのは閉じた成分）。
    const auto rowOffsets = complex.GetD1().GetRowOffsets();
    const auto columns = complex.GetD1().GetColumnIndices();
    const auto values = complex.GetD1().GetValues();
    struct Incidence
    {
        std::uint32_t m_Face = 0;
        double m_Value = 0.0;
    };
    std::vector<std::vector<Incidence>> edgeFaces(edgeCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        for (std::size_t k = rowOffsets[face]; k < rowOffsets[face + 1]; ++k)
        {
            edgeFaces[columns[k]].push_back({face, values[k]});
        }
    }
    std::vector<std::uint32_t> faceParents(faceCount);
    std::iota(faceParents.begin(), faceParents.end(), 0u);
    std::vector<bool> faceSingular(faceCount, true);
    std::vector<Entry> coexactEntries;
    coexactEntries.reserve(static_cast<std::size_t>(edgeCount) * 4);
    for (std::uint32_t edge = 0; edge < edgeCount; ++edge)
    {
        const std::vector<Incidence>& incident = edgeFaces[edge];
        if (incident.size() == 2)
        {
            Unite(faceParents, incident[0].m_Face, incident[1].m_Face);
        }
        for (const Incidence& first : incident)
        {
            for (const Incidence& second : incident)
            {
                coexactEntries.push_back({first.m_Face, second.m_Face, (first.m_Value * second.m_Value) / star.m_Star1[edge]});
            }
        }
    }
    std::vector<std::uint32_t> faceComponents(faceCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        faceComponents[face] = FindRoot(faceParents, face);
    }
    for (std::uint32_t edge = 0; edge < edgeCount; ++edge)
    {
        if (edgeFaces[edge].size() == 1)
        {
            faceSingular[faceComponents[edgeFaces[edge][0].m_Face]] = false;
        }
    }
    std::vector<double> coexactRhs(faceCount, 0.0);
    if (complex.GetD1().Apply(oneForm, coexactRhs) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    auto coexactSolve = SolveSemidefinite(coexactEntries, std::move(coexactRhs), faceComponents, faceSingular, faceCount, options);
    if (coexactSolve.has_value() == false)
    {
        return MakeGeometryError(GeometryStatus::CapacityExceeded);
    }
    result.m_CoexactSolve = coexactSolve->m_Result;
    // 閉じた成分では γ に定数 c を足しても δ2 β は変わりません。Σ β = Σ (γ + c) / ⋆2 = 0 となる c で正規化します。
    std::vector<double> gamma = std::move(coexactSolve->m_Solution);
    {
        std::vector<double> betaSums(faceCount, 0.0);
        std::vector<double> inverseStarSums(faceCount, 0.0);
        for (std::uint32_t face = 0; face < faceCount; ++face)
        {
            betaSums[faceComponents[face]] += gamma[face] / star.m_Star2[face];
            inverseStarSums[faceComponents[face]] += 1.0 / star.m_Star2[face];
        }
        for (std::uint32_t face = 0; face < faceCount; ++face)
        {
            const std::uint32_t component = faceComponents[face];
            if (faceSingular[component] == true)
            {
                gamma[face] -= betaSums[component] / inverseStarSums[component];
            }
        }
    }
    result.m_CoexactPotential.resize(faceCount);
    for (std::uint32_t face = 0; face < faceCount; ++face)
    {
        result.m_CoexactPotential[face] = gamma[face] / star.m_Star2[face];
    }
    result.m_Coexact.assign(edgeCount, 0.0);
    if (complex.GetD1().ApplyTranspose(gamma, result.m_Coexact) == false)
    {
        return MakeGeometryError(GeometryStatus::NonFiniteInput);
    }
    result.m_Harmonic.resize(edgeCount);
    for (std::uint32_t edge = 0; edge < edgeCount; ++edge)
    {
        result.m_Coexact[edge] /= star.m_Star1[edge];
        result.m_Harmonic[edge] = oneForm[edge] - result.m_Exact[edge] - result.m_Coexact[edge];
    }
    return result;
}
}
