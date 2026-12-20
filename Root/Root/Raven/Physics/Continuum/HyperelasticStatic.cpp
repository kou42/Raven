#include "Raven/Physics/Continuum/HyperelasticStatic.h"
#include "Raven/Physics/Continuum/HyperelasticTetElement.h"
#include "Raven/Physics/Continuum/LinearTetElement.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace Raven::ph::continuum
{
namespace
{
constexpr std::size_t NoUnknown = std::numeric_limits<std::size_t>::max();

std::uint32_t FindRoot(std::vector<std::uint32_t>& parents, std::uint32_t node)
{
    while (parents[node] != node)
    {
        parents[node] = parents[parents[node]];
        node = parents[node];
    }
    return node;
}

// 自由自由度の変数 x と拘束値から、全自由度の変位とセルの要素を使って Π・∇Π・接線の作用を求める目的関数です。
// DynamicObjective と DynamicHessianProduct を満たします。const の Evaluate・Apply から接線の作り直しと記録を行うため、
// それらの状態は mutable で持ちます（解法は同期的に呼ぶだけで、並行呼出はしません）。
class HyperelasticObjective
{
public:
    HyperelasticObjective(std::span<const TetCell> cells, const std::vector<LinearTetElement>& elements, const NeoHookeanMaterial& material,
                          const std::vector<std::size_t>& freeDofs, const std::vector<std::size_t>& unknowns, std::vector<double>& displacement,
                          const std::vector<double>& load, HyperelasticLoadStep& record)
        : m_Cells(cells), m_Elements(elements), m_Material(material), m_FreeDofs(freeDofs), m_Unknowns(unknowns), m_Displacement(displacement),
          m_Load(load), m_Record(record), m_Stiffness(cells.size())
    {
    }

    std::size_t GetSize() const
    {
        return m_FreeDofs.size();
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        Scatter(x);
        std::fill(gradient.begin(), gradient.end(), 0.0);
        double energy = 0.0;
        for (std::size_t cellIndex = 0; cellIndex < m_Cells.size(); ++cellIndex)
        {
            const auto force = ComputeHyperelasticElementForce(m_Elements[cellIndex], m_Material, Gather(cellIndex));
            if (force.HasValue() == false)
            {
                // 反転などで Ψ が定義されない試行点です。+∞ を返すと trust region が棄却して半径を縮めます。
                if (force.GetError().m_Status == ContinuumStatus::InvertedElement)
                {
                    ++m_Record.m_InvertedTrials;
                }
                value = std::numeric_limits<double>::infinity();
                return true;
            }
            energy += force->m_Energy;
            for (std::size_t local = 0; local < 12; ++local)
            {
                const std::size_t unknown = m_Unknowns[3 * static_cast<std::size_t>(m_Cells[cellIndex][local / 3]) + local % 3];
                if (unknown != NoUnknown)
                {
                    gradient[unknown] += force->m_Force[local];
                }
            }
        }
        for (std::size_t unknown = 0; unknown < m_FreeDofs.size(); ++unknown)
        {
            energy -= m_Load[m_FreeDofs[unknown]] * x[unknown];
            gradient[unknown] -= m_Load[m_FreeDofs[unknown]];
        }
        value = energy;
        return true;
    }

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        if (m_StiffnessPoint.size() != x.size() || std::equal(x.begin(), x.end(), m_StiffnessPoint.begin()) == false)
        {
            if (RebuildStiffness(x) == false)
            {
                return false;
            }
        }
        std::fill(product.begin(), product.end(), 0.0);
        for (std::size_t cellIndex = 0; cellIndex < m_Cells.size(); ++cellIndex)
        {
            std::array<std::size_t, 12> locals{};
            std::array<double, 12> values{};
            for (std::size_t local = 0; local < 12; ++local)
            {
                locals[local] = m_Unknowns[3 * static_cast<std::size_t>(m_Cells[cellIndex][local / 3]) + local % 3];
                values[local] = locals[local] == NoUnknown ? 0.0 : direction[locals[local]];
            }
            const math::DenseMatrix<double, 12>& stiffness = m_Stiffness[cellIndex];
            for (std::size_t row = 0; row < 12; ++row)
            {
                if (locals[row] == NoUnknown)
                {
                    continue;
                }
                double sum = 0.0;
                for (std::size_t column = 0; column < 12; ++column)
                {
                    sum += stiffness[row][column] * values[column];
                }
                product[locals[row]] += sum;
            }
        }
        return true;
    }

private:
    void Scatter(std::span<const double> x) const
    {
        for (std::size_t unknown = 0; unknown < m_FreeDofs.size(); ++unknown)
        {
            m_Displacement[m_FreeDofs[unknown]] = x[unknown];
        }
    }

    std::array<double, 12> Gather(std::size_t cellIndex) const
    {
        std::array<double, 12> result{};
        for (std::size_t local = 0; local < 12; ++local)
        {
            result[local] = m_Displacement[3 * static_cast<std::size_t>(m_Cells[cellIndex][local / 3]) + local % 3];
        }
        return result;
    }

    // 反復点 x で全要素の接線剛性を作り直し、その点の Π を記録します。
    bool RebuildStiffness(std::span<const double> x) const
    {
        Scatter(x);
        double energy = 0.0;
        for (std::size_t cellIndex = 0; cellIndex < m_Cells.size(); ++cellIndex)
        {
            const std::array<double, 12> displacement = Gather(cellIndex);
            const auto stiffness = ComputeHyperelasticElementStiffness(m_Elements[cellIndex], m_Material, displacement);
            const auto force = ComputeHyperelasticElementForce(m_Elements[cellIndex], m_Material, displacement);
            if (stiffness.HasValue() == false || force.HasValue() == false)
            {
                m_StiffnessPoint.clear();
                return false;
            }
            m_Stiffness[cellIndex] = *stiffness;
            energy += force->m_Energy;
        }
        for (std::size_t unknown = 0; unknown < m_FreeDofs.size(); ++unknown)
        {
            energy -= m_Load[m_FreeDofs[unknown]] * x[unknown];
        }
        m_StiffnessPoint.assign(x.begin(), x.end());
        m_Record.m_Energies.push_back(energy);
        return true;
    }

    std::span<const TetCell> m_Cells;
    const std::vector<LinearTetElement>& m_Elements;
    const NeoHookeanMaterial& m_Material;
    const std::vector<std::size_t>& m_FreeDofs;
    const std::vector<std::size_t>& m_Unknowns;
    std::vector<double>& m_Displacement;
    const std::vector<double>& m_Load;
    HyperelasticLoadStep& m_Record;
    mutable std::vector<math::DenseMatrix<double, 12>> m_Stiffness;
    mutable std::vector<double> m_StiffnessPoint;
};

// 固定の対角 Jacobi 前処理です（DynamicPreconditioner）。
struct DiagonalPreconditioner
{
    const std::vector<double>& m_InverseDiagonal;

    bool Apply(std::span<const double>, std::span<const double> residual, std::span<double> output) const
    {
        for (std::size_t index = 0; index < residual.size(); ++index)
        {
            output[index] = m_InverseDiagonal[index] * residual[index];
        }
        return true;
    }
};
}

ContinuumResult<HyperelasticStaticResult> SolveHyperelasticStatic(std::span<const math::DVec3> restPositions,
                                                                 std::span<const TetCell> cells,
                                                                 const NeoHookeanMaterial& material,
                                                                 std::span<const double> load,
                                                                 std::span<const DirichletCondition> conditions,
                                                                 const HyperelasticStaticOptions& options)
{
    const std::size_t nodeCount = restPositions.size();
    const std::size_t dofCount = 3 * nodeCount;
    if (options.m_LoadSteps == 0 || load.size() != dofCount || nodeCount > std::numeric_limits<std::uint32_t>::max())
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    // セルの検査と前処理の対角は、変位 0 での接線（線形剛性と同じ値）から作ります。
    auto reference = AssembleLinearElasticStiffness(restPositions, cells, LinearElasticMaterial{material.m_Lambda, material.m_Mu});
    if (reference.HasValue() == false)
    {
        return ContinuumFailure{reference.GetError()};
    }
    std::vector<LinearTetElement> elements;
    elements.reserve(cells.size());
    for (const TetCell& cell : cells)
    {
        // AssembleLinearElasticStiffness が同じ入力を受理しているため、ここでは失敗しません。
        auto element = BuildLinearTetElement({restPositions[cell[0]], restPositions[cell[1]], restPositions[cell[2]], restPositions[cell[3]]});
        if (element.HasValue() == false)
        {
            return MakeContinuumError(element.GetError().m_Status, elements.size());
        }
        elements.push_back(*element);
    }
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (std::isfinite(load[dof]) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, dof);
        }
    }
    std::vector<bool> isConstrained(dofCount, false);
    std::vector<double> prescribed(dofCount, 0.0);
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
        prescribed[dof] = condition.m_Value;
    }
    // 拘束のない連結成分の判定（SolveLinearElasticStatic と同じ規則）。
    std::vector<std::uint32_t> parents(nodeCount);
    std::iota(parents.begin(), parents.end(), 0u);
    for (const TetCell& cell : cells)
    {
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

    std::vector<std::size_t> unknowns(dofCount, NoUnknown);
    std::vector<std::size_t> freeDofs;
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (isConstrained[dof] == false)
        {
            unknowns[dof] = freeDofs.size();
            freeDofs.push_back(dof);
        }
    }
    std::vector<double> diagonal(dofCount, 0.0);
    if (reference->GetDiagonal(diagonal) == false)
    {
        return MakeContinuumError(ContinuumStatus::SolveFailed);
    }
    std::vector<double> inverseDiagonal(freeDofs.size(), 0.0);
    for (std::size_t unknown = 0; unknown < freeDofs.size(); ++unknown)
    {
        const double value = diagonal[freeDofs[unknown]];
        if ((value > 0.0) == false || std::isfinite(value) == false)
        {
            return MakeContinuumError(ContinuumStatus::SolveFailed);
        }
        inverseDiagonal[unknown] = 1.0 / value;
    }

    HyperelasticStaticResult result;
    result.m_UnknownCount = freeDofs.size();
    result.m_Displacement.assign(dofCount, 0.0);
    result.m_Reaction.assign(dofCount, 0.0);
    std::vector<double> stepLoad(dofCount, 0.0);
    std::vector<double> solution(freeDofs.size(), 0.0);
    math::PreconditionedTrustRegionWorkspace<double> workspace;
    workspace.Reserve(freeDofs.size());
    const DiagonalPreconditioner preconditioner{inverseDiagonal};
    for (std::size_t step = 1; step <= options.m_LoadSteps; ++step)
    {
        const double fraction = static_cast<double>(step) / static_cast<double>(options.m_LoadSteps);
        for (std::size_t dof = 0; dof < dofCount; ++dof)
        {
            stepLoad[dof] = fraction * load[dof];
            if (isConstrained[dof] == true)
            {
                result.m_Displacement[dof] = fraction * prescribed[dof];
            }
        }
        HyperelasticLoadStep record;
        if (freeDofs.empty() == true)
        {
            record.m_Optimization.m_Status = math::LargeScaleOptimizationStatus::Converged;
            record.m_Optimization.m_GradientNorm = 0.0;
            result.m_Steps.push_back(std::move(record));
            continue;
        }
        const HyperelasticObjective objective(cells, elements, material, freeDofs, unknowns, result.m_Displacement, stepLoad, record);
        record.m_Optimization = math::MinimizePreconditionedTrustRegionNewtonCG<double>(objective, objective, preconditioner, solution, workspace,
                                                                                      options.m_TrustRegion);
        // 最後に受理した点（solution）を変位に戻します（目的関数は試行点で変位を書き換えるため）。
        for (std::size_t unknown = 0; unknown < freeDofs.size(); ++unknown)
        {
            result.m_Displacement[freeDofs[unknown]] = solution[unknown];
        }
        if (std::isfinite(record.m_Optimization.m_Objective) == true)
        {
            record.m_Energies.push_back(record.m_Optimization.m_Objective);
        }
        const bool isConverged = record.m_Optimization.m_Status == math::LargeScaleOptimizationStatus::Converged;
        result.m_Steps.push_back(std::move(record));
        if (isConverged == false)
        {
            break;
        }
    }

    // 反力 r_c = f_int,c − f_c（最後に解いた増分の外力）。
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex)
    {
        std::array<double, 12> displacement{};
        for (std::size_t local = 0; local < 12; ++local)
        {
            displacement[local] = result.m_Displacement[3 * static_cast<std::size_t>(cells[cellIndex][local / 3]) + local % 3];
        }
        const auto force = ComputeHyperelasticElementForce(elements[cellIndex], material, displacement);
        if (force.HasValue() == false)
        {
            // 最後に受理した点は有限の Π を持つため、通常ここには来ません（初期点が反転している場合のみ）。
            continue;
        }
        for (std::size_t local = 0; local < 12; ++local)
        {
            const std::size_t dof = 3 * static_cast<std::size_t>(cells[cellIndex][local / 3]) + local % 3;
            if (isConstrained[dof] == true)
            {
                result.m_Reaction[dof] += force->m_Force[local];
            }
        }
    }
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (isConstrained[dof] == true)
        {
            result.m_Reaction[dof] -= stepLoad[dof];
        }
    }
    return result;
}
}
