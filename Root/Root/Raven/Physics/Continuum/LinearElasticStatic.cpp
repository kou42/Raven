#include "Raven/Physics/Continuum/LinearElasticStatic.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace Raven::ph::continuum
{
namespace
{
constexpr std::size_t NoUnknown = std::numeric_limits<std::size_t>::max();

std::uint32_t FindRoot(std::vector<std::uint32_t>& parents, std::uint32_t node)
{
    while (parents[node] != node)
    {
        // 経路半減で木を浅く保ちます。
        parents[node] = parents[parents[node]];
        node = parents[node];
    }
    return node;
}
}

ContinuumResult<LinearElasticStaticResult> SolveLinearElasticStatic(const math::SparseMatrix<double>& stiffness,
                                                                   std::span<const TetCell> cells,
                                                                   std::span<const double> load,
                                                                   std::span<const DirichletCondition> conditions,
                                                                   const math::IterativeSolveOptions<double>& options)
{
    using Entry = math::SparseMatrix<double>::Entry;
    const std::size_t dofCount = stiffness.GetSize();
    if (dofCount == 0 || dofCount % 3 != 0 || stiffness.GetColumnCount() != dofCount || load.size() != dofCount)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    const std::size_t nodeCount = dofCount / 3;
    if (nodeCount > std::numeric_limits<std::uint32_t>::max())
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (std::isfinite(load[dof]) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, dof);
        }
    }

    LinearElasticStaticResult result;
    result.m_Displacement.assign(dofCount, 0.0);
    result.m_Reaction.assign(dofCount, 0.0);
    std::vector<bool> isConstrained(dofCount, false);
    for (std::size_t index = 0; index < conditions.size(); ++index)
    {
        const DirichletCondition& condition = conditions[index];
        if (condition.m_Node >= nodeCount || condition.m_Axis >= 3)
        {
            return MakeContinuumError(ContinuumStatus::IndexOutOfRange, index);
        }
        if (std::isfinite(condition.m_Value) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, index);
        }
        const std::size_t dof = 3 * static_cast<std::size_t>(condition.m_Node) + condition.m_Axis;
        if (isConstrained[dof] == true)
        {
            return MakeContinuumError(ContinuumStatus::InvalidArgument, index);
        }
        isConstrained[dof] = true;
        result.m_Displacement[dof] = condition.m_Value;
    }

    // セルでつながる節点を Union-Find でまとめ、拘束を 1 つも持たない成分を検出します（剛体の並進が自由で K_ff が特異になるため）。
    // 根は成分の最小節点番号になるよう、小さい根へ合併します。
    std::vector<std::uint32_t> parents(nodeCount);
    std::iota(parents.begin(), parents.end(), 0u);
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        const TetCell& cell = cells[cellIndex];
        for (const std::uint32_t node : cell)
        {
            if (node >= nodeCount)
            {
                return MakeContinuumError(ContinuumStatus::IndexOutOfRange, cellIndex);
            }
        }
        for (std::size_t corner = 1; corner < 4; ++corner)
        {
            const std::uint32_t first = FindRoot(parents, cell[0]);
            const std::uint32_t second = FindRoot(parents, cell[corner]);
            if (first != second)
            {
                parents[std::max(first, second)] = std::min(first, second);
            }
        }
    }
    std::vector<bool> hasConstraint(nodeCount, false);
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (isConstrained[dof] == true)
        {
            hasConstraint[FindRoot(parents, static_cast<std::uint32_t>(dof / 3))] = true;
        }
    }
    for (std::uint32_t node = 0; node < nodeCount; ++node)
    {
        const std::uint32_t root = FindRoot(parents, node);
        if (hasConstraint[root] == false)
        {
            return MakeContinuumError(ContinuumStatus::Unconstrained, root);
        }
    }

    // 自由自由度に未知数番号を振ります。
    std::vector<std::size_t> unknowns(dofCount, NoUnknown);
    std::size_t unknownCount = 0;
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (isConstrained[dof] == false)
        {
            unknowns[dof] = unknownCount;
            ++unknownCount;
        }
    }
    result.m_UnknownCount = unknownCount;

    const std::span<const std::size_t> offsets = stiffness.GetRowOffsets();
    const std::span<const std::size_t> columns = stiffness.GetColumnIndices();
    const std::span<const double> values = stiffness.GetValues();
    if (unknownCount == 0)
    {
        result.m_Solve = {math::MatrixFreeStatus::Converged, 0.0, 0};
    }
    else
    {
        // K_ff u_f = f_f − K_fc u_c を組みます。拘束列の寄与は右辺へ移します。
        std::vector<double> rhs(unknownCount, 0.0);
        std::vector<Entry> entries;
        entries.reserve(values.size());
        for (std::size_t row = 0; row < dofCount; ++row)
        {
            const std::size_t rowUnknown = unknowns[row];
            if (rowUnknown == NoUnknown)
            {
                continue;
            }
            rhs[rowUnknown] += load[row];
            for (std::size_t position = offsets[row]; position < offsets[row + 1]; ++position)
            {
                const std::size_t column = columns[position];
                if (unknowns[column] != NoUnknown)
                {
                    entries.push_back({rowUnknown, unknowns[column], values[position]});
                }
                else
                {
                    rhs[rowUnknown] -= values[position] * result.m_Displacement[column];
                }
            }
        }
        auto reduced = math::SparseMatrix<double>::FromCOO(unknownCount, unknownCount, entries);
        std::vector<double> diagonal(unknownCount, 0.0);
        if (reduced.has_value() == false || reduced->GetDiagonal(diagonal) == false)
        {
            return MakeContinuumError(ContinuumStatus::SolveFailed);
        }
        // SPD の系の対角は正です。どのセルにも属さない節点の自由自由度などで対角が 0 になると Jacobi を作れません。
        // （拘束のない成分は上で除いているため、ここに来るのは成分内で一部の自由度だけが拘束されていない孤立節点などです。）
        const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
        if (jacobi.has_value() == false)
        {
            return MakeContinuumError(ContinuumStatus::SolveFailed);
        }
        std::vector<double> solution(unknownCount, 0.0);
        result.m_Solve = math::SolveMatrixFreePCG<double>(*reduced, rhs, solution, *jacobi, options);
        for (std::size_t dof = 0; dof < dofCount; ++dof)
        {
            if (unknowns[dof] != NoUnknown)
            {
                result.m_Displacement[dof] = solution[unknowns[dof]];
            }
        }
    }

    // 反力 r_c = (K u)_c − f_c（拘束自由度だけ）。
    for (std::size_t row = 0; row < dofCount; ++row)
    {
        if (isConstrained[row] == false)
        {
            continue;
        }
        double sum = 0.0;
        for (std::size_t position = offsets[row]; position < offsets[row + 1]; ++position)
        {
            sum += values[position] * result.m_Displacement[columns[position]];
        }
        result.m_Reaction[row] = sum - load[row];
    }
    return result;
}
}
