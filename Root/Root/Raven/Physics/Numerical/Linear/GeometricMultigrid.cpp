#include "Raven/Physics/Numerical/Linear/GeometricMultigrid.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>

namespace Raven::ph::numerical
{
namespace
{
constexpr std::size_t CoarsestSize = 32;
constexpr double SmootherRelaxation = 2.0 / 3.0;

std::uint32_t ParentCell(std::size_t cell, GridIndex fine, GridIndex coarse)
{
    const auto x = cell % fine[0] / 2;
    const auto y = cell / fine[0] % fine[1] / 2;
    const auto z = cell / fine[0] / fine[1] / 2;
    return static_cast<std::uint32_t>(x + coarse[0] * (y + coarse[1] * z));
}
}

GeometricMultigrid::Level GeometricMultigrid::MakeLevel(GridIndex extent)
{
    const auto count = static_cast<std::size_t>(extent[0]) * extent[1] * extent[2];
    Level level;
    level.m_Extent = extent;
    level.m_Rows.resize(count);
    for (std::size_t cell = 0; cell < count; ++cell)
    {
        // 重みゼロのスロットも有効な番地を指し、Apply の内側で境界分岐を行わない。
        level.m_Rows[cell].m_Neighbors.fill(static_cast<std::uint32_t>(cell));
    }
    level.m_Rhs.resize(count);
    level.m_Value.resize(count);
    level.m_Residual.resize(count);
    return level;
}

double GeometricMultigrid::Diagonal(const Row& row)
{
    return std::accumulate(row.m_Weights.begin(), row.m_Weights.end(), row.m_Shift);
}

double GeometricMultigrid::ApplyRow(const Row& row, std::span<const double> input, std::size_t cell)
{
    const double center = input[cell];
    double value = row.m_Shift * center;
    for (std::size_t direction = 0; direction < row.m_Weights.size(); ++direction)
    {
        value += row.m_Weights[direction] * (center - input[row.m_Neighbors[direction]]);
    }
    return value;
}

std::optional<GeometricMultigrid> GeometricMultigrid::Create(const PoissonOperator& op)
{
    if (op.GetSize() == 0 || op.GetSize() > (std::numeric_limits<std::uint32_t>::max)())
    {
        return std::nullopt;
    }
    GeometricMultigrid result;
    result.m_Levels.push_back(MakeLevel(op.m_Cells.GetExtent()));
    auto& fine = result.m_Levels.front();
    const bool isPinned = op.m_ReferenceValue.has_value();
    for (std::size_t cell = 0; cell < op.GetSize(); ++cell)
    {
        fine.m_Rows[cell].m_Shift = op.m_DirichletDiagonal[cell];
    }
    for (std::size_t cell = 0; cell < op.GetSize(); ++cell)
    {
        for (std::size_t axis = 0; axis < fine.m_Extent.size(); ++axis)
        {
            const double weight = op.m_PositiveWeights[cell][axis];
            if (weight == 0.0)
            {
                continue;
            }
            const auto neighbor = op.PositiveNeighbor(cell, axis);
            if (isPinned && (cell == 0 || neighbor == 0))
            {
                // 基準セルの列は除去済み。相手側に残る対角寄与も粗格子へ引き継ぐ。
                fine.m_Rows[cell == 0 ? neighbor : cell].m_Shift += weight;
                continue;
            }
            auto& lower = fine.m_Rows[cell];
            auto& upper = fine.m_Rows[neighbor];
            lower.m_Weights[2 * axis] = weight;
            lower.m_Neighbors[2 * axis] = static_cast<std::uint32_t>(neighbor);
            upper.m_Weights[2 * axis + 1] = weight;
            upper.m_Neighbors[2 * axis + 1] = static_cast<std::uint32_t>(cell);
        }
    }
    if (isPinned)
    {
        fine.m_Rows[0].m_Shift = 1.0;
    }

    while (result.m_Levels.back().m_Rows.size() > CoarsestSize)
    {
        auto& level = result.m_Levels.back();
        const auto extent = level.m_Extent;
        const GridIndex half{ (extent[0] - 1) / 2 + 1, (extent[1] - 1) / 2 + 1, (extent[2] - 1) / 2 + 1 };
        auto coarse = MakeLevel(half);
        level.m_Parent.resize(level.m_Rows.size());
        for (std::size_t cell = 0; cell < level.m_Rows.size(); ++cell)
        {
            level.m_Parent[cell] = ParentCell(cell, extent, half);
        }
        for (std::size_t cell = 0; cell < level.m_Rows.size(); ++cell)
        {
            const auto parent = level.m_Parent[cell];
            const auto& row = level.m_Rows[cell];
            auto& combined = coarse.m_Rows[parent];
            combined.m_Shift += row.m_Shift;
            for (std::size_t d = 0; d < row.m_Weights.size(); ++d)
            {
                const auto neighbor = level.m_Parent[row.m_Neighbors[d]];
                if (neighbor != parent && row.m_Weights[d] > 0.0)
                {
                    // Galerkin P^T A P。集約内部の面は相殺され、界面・周期端の結合を残す。
                    combined.m_Neighbors[d] = neighbor;
                    combined.m_Weights[d] += row.m_Weights[d];
                }
            }
        }
        result.m_Levels.push_back(std::move(coarse));
    }
    for (auto& level : result.m_Levels)
    {
        for (auto& row : level.m_Rows)
        {
            const double diagonal = Diagonal(row);
            if (std::isfinite(diagonal) == false || diagonal <= 0.0)
            {
                return std::nullopt;
            }
            row.m_SmootherWeight = SmootherRelaxation / diagonal;
            if (std::isfinite(row.m_SmootherWeight) == false)
            {
                return std::nullopt;
            }
        }
    }
    return result.FactorCoarsest() ? std::optional(std::move(result)) : std::nullopt;
}

bool GeometricMultigrid::FactorCoarsest()
{
    const auto& rows = m_Levels.back().m_Rows;
    const auto count = rows.size();
    m_CoarseFactor.assign(count * count, 0.0);
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& row = rows[i];
        m_CoarseFactor[i * count + i] = Diagonal(row);
        for (std::size_t d = 0; d < row.m_Weights.size(); ++d)
        {
            m_CoarseFactor[i * count + row.m_Neighbors[d]] -= row.m_Weights[d];
        }
        for (std::size_t j = 0; j <= i; ++j)
        {
            double value = m_CoarseFactor[i * count + j];
            for (std::size_t k = 0; k < j; ++k)
            {
                value -= m_CoarseFactor[i * count + k] * m_CoarseFactor[j * count + k];
            }
            if (std::isfinite(value) == false || (i == j && value <= 0.0))
            {
                return false;
            }
            m_CoarseFactor[i * count + j] = i == j ? std::sqrt(value) : value / m_CoarseFactor[j * count + j];
        }
    }
    return true;
}

void GeometricMultigrid::SolveCoarsest(Level& level)
{
    const auto count = level.m_Rows.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        double value = level.m_Rhs[i];
        for (std::size_t j = 0; j < i; ++j)
        {
            value -= m_CoarseFactor[i * count + j] * level.m_Value[j];
        }
        level.m_Value[i] = value / m_CoarseFactor[i * count + i];
    }
    for (std::size_t i = count; i-- > 0;)
    {
        double value = level.m_Value[i];
        for (std::size_t j = i + 1; j < count; ++j)
        {
            value -= m_CoarseFactor[j * count + i] * level.m_Value[j];
        }
        level.m_Value[i] = value / m_CoarseFactor[i * count + i];
    }
}

void GeometricMultigrid::ComputeResidual(Level& level)
{
    for (std::size_t i = 0; i < level.m_Rows.size(); ++i)
    {
        level.m_Residual[i] = level.m_Rhs[i] - ApplyRow(level.m_Rows[i], level.m_Value, i);
    }
}

void GeometricMultigrid::Smooth(Level& level)
{
    for (int sweep = 0; sweep < 3; ++sweep)
    {
        for (std::size_t i = 0; i < level.m_Rows.size(); ++i)
        {
            const auto& row = level.m_Rows[i];
            const double residual = level.m_Rhs[i] - ApplyRow(row, level.m_Value, i);
            level.m_Residual[i] = level.m_Value[i] + row.m_SmootherWeight * residual;
        }
        level.m_Residual.swap(level.m_Value);
    }
}

void GeometricMultigrid::Cycle(std::size_t depth)
{
    auto& level = m_Levels[depth];
    if (depth + 1 == m_Levels.size())
    {
        SolveCoarsest(level);
        return;
    }
    auto& coarse = m_Levels[depth + 1];
    Smooth(level);
    ComputeResidual(level);
    std::fill(coarse.m_Rhs.begin(), coarse.m_Rhs.end(), 0.0);
    std::fill(coarse.m_Value.begin(), coarse.m_Value.end(), 0.0);
    // 区分一定の補間とその転置を用い、粗格子補正に別の境界近似を持ち込まない。
    for (std::size_t i = 0; i < level.m_Parent.size(); ++i)
    {
        coarse.m_Rhs[level.m_Parent[i]] += level.m_Residual[i];
    }
    Cycle(depth + 1);
    for (std::size_t i = 0; i < level.m_Parent.size(); ++i)
    {
        level.m_Value[i] += coarse.m_Value[level.m_Parent[i]];
    }
    Smooth(level);
}

LinearSolveResult GeometricMultigrid::Solve(std::span<const double> rhs, std::span<double> solution,
    const LinearSolveOptions& options)
{
    if (m_Levels.empty())
    {
        return {};
    }
    auto& level = m_Levels.front();
    const auto count = level.m_Rows.size();
    const std::less<const double*> before;
    if (rhs.size() != count || solution.size() != count ||
        (before(rhs.data(), solution.data() + count) && before(solution.data(), rhs.data() + count)) ||
        std::isfinite(options.m_RelativeTolerance) == false || options.m_RelativeTolerance < 0.0 ||
        options.m_RelativeTolerance >= 1.0 || std::isfinite(options.m_AbsoluteTolerance) == false ||
        options.m_AbsoluteTolerance < 0.0)
    {
        return {};
    }
    const double rhsNorm = LinearNorm(rhs);
    if (std::isfinite(rhsNorm) == false || std::isfinite(LinearNorm(solution)) == false)
    {
        return {};
    }
    std::copy(rhs.begin(), rhs.end(), level.m_Rhs.begin());
    std::copy(solution.begin(), solution.end(), level.m_Value.begin());
    const double threshold = std::max(options.m_AbsoluteTolerance, options.m_RelativeTolerance * rhsNorm);
    ComputeResidual(level);
    double residual = LinearNorm(level.m_Residual);
    if (std::isfinite(residual) == false)
    {
        return { LinearStatus::Breakdown, 0, residual };
    }
    std::size_t cycles = 0;
    while (cycles < options.m_MaxIterations && residual > threshold)
    {
        Cycle(0);
        ComputeResidual(level);
        const double next = LinearNorm(level.m_Residual);
        if (std::isfinite(next) == false || std::isfinite(LinearNorm(level.m_Value)) == false)
        {
            return { LinearStatus::Breakdown, cycles, residual };
        }
        std::copy(level.m_Value.begin(), level.m_Value.end(), solution.begin());
        residual = next;
        ++cycles;
    }
    return { residual <= threshold ? LinearStatus::Converged : LinearStatus::IterationLimit, cycles, residual };
}

} // namespace Raven::ph::numerical
