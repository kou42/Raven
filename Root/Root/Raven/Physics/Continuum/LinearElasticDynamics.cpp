#include "Raven/Physics/Continuum/LinearElasticDynamics.h"
#include <cmath>
#include <limits>

namespace Raven::ph::continuum
{
namespace
{
bool IsPositiveFinite(double value)
{
    return std::isfinite(value) == true && value > 0.0;
}
}

ContinuumResult<LinearElasticNewmarkSystem> PrepareLinearElasticNewmark(const math::SparseMatrix<double>& stiffness,
                                                                       std::span<const double> nodeMass,
                                                                       std::span<const DirichletCondition> conditions,
                                                                       double timeStep)
{
    using Entry = math::SparseMatrix<double>::Entry;
    const std::size_t dofCount = stiffness.GetSize();
    if (dofCount == 0 || dofCount % 3 != 0 || stiffness.GetColumnCount() != dofCount || nodeMass.size() != dofCount / 3 ||
        IsPositiveFinite(timeStep) == false)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    const std::size_t nodeCount = dofCount / 3;
    LinearElasticNewmarkSystem system;
    system.m_TimeStep = timeStep;
    system.m_Mass.resize(dofCount);
    for (std::size_t node = 0; node < nodeCount; ++node)
    {
        // 質量 0 の節点は有効行列の対角が K だけになり、どのセルにも属さなければ 0 で Jacobi を作れないため、正の質量を要求します。
        if (IsPositiveFinite(nodeMass[node]) == false)
        {
            return MakeContinuumError(ContinuumStatus::InvalidArgument, node);
        }
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            system.m_Mass[3 * node + axis] = nodeMass[node];
        }
    }
    system.m_PrescribedDisplacement.assign(dofCount, 0.0);
    system.m_IsConstrained.assign(dofCount, false);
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
        if (system.m_IsConstrained[dof] == true)
        {
            return MakeContinuumError(ContinuumStatus::InvalidArgument, index);
        }
        system.m_IsConstrained[dof] = true;
        system.m_PrescribedDisplacement[dof] = condition.m_Value;
    }

    constexpr std::size_t noUnknown = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> unknowns(dofCount, noUnknown);
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (system.m_IsConstrained[dof] == false)
        {
            unknowns[dof] = system.m_FreeDofs.size();
            system.m_FreeDofs.push_back(dof);
        }
    }
    const std::size_t unknownCount = system.m_FreeDofs.size();
    system.m_PrescribedForce.assign(unknownCount, 0.0);
    if (unknownCount == 0)
    {
        return system;
    }

    // K_ff + 4/Δt² M_ff を組み、拘束列の寄与 K_fc u_c を別に保持します（SolveLinearElasticStatic と同じ行の走査）。
    const double massScale = 4.0 / (timeStep * timeStep);
    const std::span<const std::size_t> offsets = stiffness.GetRowOffsets();
    const std::span<const std::size_t> columns = stiffness.GetColumnIndices();
    const std::span<const double> values = stiffness.GetValues();
    std::vector<Entry> entries;
    entries.reserve(values.size() + unknownCount);
    for (std::size_t rowUnknown = 0; rowUnknown < unknownCount; ++rowUnknown)
    {
        const std::size_t row = system.m_FreeDofs[rowUnknown];
        entries.push_back({rowUnknown, rowUnknown, massScale * system.m_Mass[row]});
        for (std::size_t position = offsets[row]; position < offsets[row + 1]; ++position)
        {
            const std::size_t column = columns[position];
            if (unknowns[column] != noUnknown)
            {
                entries.push_back({rowUnknown, unknowns[column], values[position]});
            }
            else
            {
                system.m_PrescribedForce[rowUnknown] += values[position] * system.m_PrescribedDisplacement[column];
            }
        }
    }
    auto effective = math::SparseMatrix<double>::FromCOO(unknownCount, unknownCount, entries);
    system.m_EffectiveDiagonal.assign(unknownCount, 0.0);
    if (effective.has_value() == false || effective->GetDiagonal(system.m_EffectiveDiagonal) == false ||
        math::MatrixFreeJacobi<double>::FromDiagonal(system.m_EffectiveDiagonal).has_value() == false)
    {
        return MakeContinuumError(ContinuumStatus::SolveFailed);
    }
    system.m_Effective = std::move(*effective);
    return system;
}

ContinuumResult<LinearElasticDynamicsState> InitializeLinearElasticDynamics(const math::SparseMatrix<double>& stiffness,
                                                                            const LinearElasticNewmarkSystem& system,
                                                                            std::span<const double> load,
                                                                            std::span<const double> displacement,
                                                                            std::span<const double> velocity)
{
    const std::size_t dofCount = system.m_Mass.size();
    if (stiffness.GetSize() != dofCount || stiffness.GetColumnCount() != dofCount || load.size() != dofCount ||
        displacement.size() != dofCount || velocity.size() != dofCount)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (std::isfinite(load[dof]) == false || std::isfinite(displacement[dof]) == false || std::isfinite(velocity[dof]) == false)
        {
            return MakeContinuumError(ContinuumStatus::NonFiniteInput, dof);
        }
    }
    LinearElasticDynamicsState state;
    state.m_Displacement.assign(displacement.begin(), displacement.end());
    state.m_Velocity.assign(velocity.begin(), velocity.end());
    state.m_Acceleration.assign(dofCount, 0.0);
    for (std::size_t dof = 0; dof < dofCount; ++dof)
    {
        if (system.m_IsConstrained[dof] == true)
        {
            state.m_Displacement[dof] = system.m_PrescribedDisplacement[dof];
            state.m_Velocity[dof] = 0.0;
        }
    }
    std::vector<double> internal(dofCount, 0.0);
    if (stiffness.Apply(state.m_Displacement, internal) == false)
    {
        return MakeContinuumError(ContinuumStatus::NonFiniteInput);
    }
    for (const std::size_t dof : system.m_FreeDofs)
    {
        state.m_Acceleration[dof] = (load[dof] - internal[dof]) / system.m_Mass[dof];
    }
    return state;
}

ContinuumResult<math::MatrixFreeResult<double>> AdvanceLinearElasticNewmark(const LinearElasticNewmarkSystem& system,
                                                                           std::span<const double> load,
                                                                           LinearElasticDynamicsState& state,
                                                                           const math::IterativeSolveOptions<double>& options)
{
    const std::size_t dofCount = system.m_Mass.size();
    if (load.size() != dofCount || state.m_Displacement.size() != dofCount || state.m_Velocity.size() != dofCount ||
        state.m_Acceleration.size() != dofCount)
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
    const std::size_t unknownCount = system.m_FreeDofs.size();
    if (unknownCount == 0)
    {
        return math::MatrixFreeResult<double>{math::MatrixFreeStatus::Converged, 0.0, 0};
    }
    const double timeStep = system.m_TimeStep;
    const double massScale = 4.0 / (timeStep * timeStep);
    // 右辺 f_{n+1} + M (4/Δt² u_n + 4/Δt v_n + a_n) − K_fc u_c と、初期値（一定加速度の予測子 u_n + Δt v_n + Δt²/4 a_n）。
    // 予測子を初期値にするのは、Δt が小さいほど u_{n+1} に近く PCG の反復を減らせるためです（解そのものは初期値によりません）。
    std::vector<double> rhs(unknownCount, 0.0);
    std::vector<double> solution(unknownCount, 0.0);
    for (std::size_t unknown = 0; unknown < unknownCount; ++unknown)
    {
        const std::size_t dof = system.m_FreeDofs[unknown];
        const double u = state.m_Displacement[dof];
        const double v = state.m_Velocity[dof];
        const double a = state.m_Acceleration[dof];
        rhs[unknown] = load[dof] + system.m_Mass[dof] * (massScale * u + 4.0 / timeStep * v + a) - system.m_PrescribedForce[unknown];
        solution[unknown] = u + timeStep * v + 0.25 * timeStep * timeStep * a;
    }
    const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(system.m_EffectiveDiagonal);
    if (system.m_Effective.has_value() == false || jacobi.has_value() == false)
    {
        return MakeContinuumError(ContinuumStatus::SolveFailed);
    }
    const math::MatrixFreeResult<double> solve = math::SolveMatrixFreePCG<double>(*system.m_Effective, rhs, solution, *jacobi, options);
    for (std::size_t unknown = 0; unknown < unknownCount; ++unknown)
    {
        const std::size_t dof = system.m_FreeDofs[unknown];
        const double next = solution[unknown];
        // a_{n+1} = 4/Δt² (u_{n+1} − u_n − Δt v_n) − a_n、v_{n+1} = v_n + Δt/2 (a_n + a_{n+1})。
        const double acceleration = massScale * (next - state.m_Displacement[dof] - timeStep * state.m_Velocity[dof]) - state.m_Acceleration[dof];
        state.m_Velocity[dof] += 0.5 * timeStep * (state.m_Acceleration[dof] + acceleration);
        state.m_Acceleration[dof] = acceleration;
        state.m_Displacement[dof] = next;
    }
    return solve;
}
}
