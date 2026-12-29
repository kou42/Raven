#include "Raven/Physics/Continuum/ContinuumDynamicsParticipant.h"

#include "Raven/Physics/Continuum/ContinuumWorld.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

namespace Raven::ph::continuum
{
namespace
{
// 変位が大きいときに認める丸め誤差です。有効行列と変位の積の大きさに対する比で、求解の既定の許容誤差と同じ値にします。
constexpr double RoundingTolerance = 1e-12;
}

ContinuumDynamicsParticipant::~ContinuumDynamicsParticipant()
{
    if (m_pWorld != nullptr)
    {
        m_pWorld->UnregisterParticipant(*this);
    }
}

std::size_t ContinuumDynamicsParticipant::RuntimeState::GetAllocatedBytes() const
{
    std::size_t valueCount = m_Accepted.m_Displacement.capacity() + m_Accepted.m_Velocity.capacity()
        + m_Accepted.m_Acceleration.capacity() + m_AcceptedLoad.capacity() + m_NextLoad.capacity();
    if (m_Output.has_value() == true)
    {
        valueCount += m_Output->m_Displacement.capacity() + m_Output->m_Velocity.capacity();
    }
    return valueCount * sizeof(double);
}

void ContinuumDynamicsParticipant::CaptureRuntimeState(RuntimeState& state) const
{
    state.m_PreparationId = m_PreparationId;
    state.m_Stamp = m_Stamp;
    state.m_Output = m_Output;
    if (m_Prepared.has_value() == true)
    {
        state.m_Accepted = m_Prepared->m_Accepted;
        state.m_AcceptedLoad = m_Prepared->m_AcceptedLoad;
        state.m_NextLoad = m_Prepared->m_NextLoad;
    }
}

bool ContinuumDynamicsParticipant::CanRestoreRuntimeState(const RuntimeState& state) const
{
    return state.m_PreparationId == m_PreparationId;
}

void ContinuumDynamicsParticipant::RestoreRuntimeState(RuntimeState& state) noexcept
{
    m_Stamp = state.m_Stamp;
    // 番号は巻き戻すと再び使われるため、公開済みの値も戻し、番号だけで最新と判断されないようにします。
    m_Output.swap(state.m_Output);
    if (m_Prepared.has_value() == true)
    {
        std::swap(m_Prepared->m_Accepted, state.m_Accepted);
        m_Prepared->m_AcceptedLoad.swap(state.m_AcceptedLoad);
        m_Prepared->m_NextLoad.swap(state.m_NextLoad);
    }
}

ContinuumResult<ContinuumDynamicsStamp> ContinuumDynamicsParticipant::Prepare(const ContinuumDynamicsDefinition& definition,
                                                                              std::span<const double> load,
                                                                              std::span<const double> displacement,
                                                                              std::span<const double> velocity)
{
    // 採用済みの状態や公開済みの値を初期値に渡せるよう、作り終えてから古い系を破棄します。
    auto prepared = MakePrepared(definition, load, displacement, velocity);
    Reset();
    if (prepared.HasValue() == false)
    {
        return ContinuumFailure{prepared.GetError()};
    }
    m_Prepared.emplace(std::move(*prepared));
    static std::atomic<std::uint64_t> s_NextPreparationId{1};
    m_PreparationId = s_NextPreparationId.fetch_add(1, std::memory_order_relaxed);
    ++m_DefinitionGeneration;
    m_Stamp.m_DefinitionGeneration = m_DefinitionGeneration;
    return m_Stamp;
}

bool ContinuumDynamicsParticipant::SetLoad(std::span<const double> load)
{
    if (m_Prepared.has_value() == false || load.size() != m_Prepared->m_NextLoad.size()
        || std::all_of(load.begin(), load.end(), [](double value) { return std::isfinite(value); }) == false)
    {
        return false;
    }
    std::copy(load.begin(), load.end(), m_Prepared->m_NextLoad.begin());
    return true;
}

ContinuumStepOutcome ContinuumDynamicsParticipant::StepSimulation(const ContinuumStepInput& input)
{
    m_Report = {};
    if (m_Prepared.has_value() == false)
    {
        return Reject(ContinuumStepOutcome::NotPrepared);
    }
    Prepared& prepared = *m_Prepared;
    // 有効行列は準備時の時間刻みで作っているため、丸めの差も含めて同じ値だけを受け付けます。
    if (input.m_TimeStep != prepared.m_System.m_TimeStep)
    {
        return Reject(ContinuumStepOutcome::TimeStepMismatch);
    }

    // AdvanceLinearElasticNewmark は未収束でも状態を更新するため、採用済みの状態を直接渡しません。
    prepared.m_Candidate = prepared.m_Accepted;
    const auto solve = AdvanceLinearElasticNewmark(prepared.m_System, prepared.m_NextLoad, prepared.m_Candidate, prepared.m_Solve);
    if (solve.HasValue() == false)
    {
        m_Report.m_Error = solve.GetError();
        return Reject(ContinuumStepOutcome::Failed);
    }
    m_Report.m_Solve = *solve;
    const LinearElasticDynamicsModel model{prepared.m_Stiffness, prepared.m_RestPositions, prepared.m_System};
    auto diagnostics =
        DiagnoseLinearElasticStep(model, prepared.m_AcceptedLoad, prepared.m_Accepted, prepared.m_NextLoad, prepared.m_Candidate, *solve, {});
    if (diagnostics.HasValue() == false)
    {
        m_Report.m_Error = diagnostics.GetError();
        return Reject(ContinuumStepOutcome::Failed);
    }
    m_Report.m_Diagnostics = std::move(*diagnostics);
    const ContinuumFreeResidual& residual = m_Report.m_Diagnostics->m_Residual;
    if (residual.m_ForceScale > 0.0)
    {
        m_Report.m_RelativeResidual = residual.m_Max / residual.m_ForceScale;
    }
    if (m_Report.m_Diagnostics->m_Evaluation != ContinuumEvaluation::Evaluated)
    {
        return Reject(ContinuumStepOutcome::NotConverged);
    }
    // NaN との比較が合格にならないよう、上限以下であることを条件にします。
    const double allowedResidual = prepared.m_ResidualTolerance * residual.m_ForceScale + RoundingTolerance * residual.m_RoundingScale;
    const bool isWithinTolerance = residual.m_Max <= allowedResidual;
    if (isWithinTolerance == false)
    {
        return Reject(ContinuumStepOutcome::ResidualExceeded);
    }

    std::swap(prepared.m_Accepted, prepared.m_Candidate);
    prepared.m_AcceptedLoad = prepared.m_NextLoad;
    ++m_Stamp.m_StateGeneration;
    m_Stamp.m_Tick = input.m_Tick;
    m_Stamp.m_TimeSeconds = input.m_TimeSeconds;
    ++m_Statistics.m_AcceptedSteps;
    m_Report.m_Outcome = ContinuumStepOutcome::Accepted;
    return m_Report.m_Outcome;
}

void ContinuumDynamicsParticipant::SynchronizeOutputs()
{
    if (m_Prepared.has_value() == false || (m_Output.has_value() && m_Output->m_Stamp == m_Stamp))
    {
        return;
    }
    if (m_Output.has_value() == false)
    {
        m_Output.emplace();
    }
    m_Output->m_Stamp = m_Stamp;
    m_Output->m_Displacement = m_Prepared->m_Accepted.m_Displacement;
    m_Output->m_Velocity = m_Prepared->m_Accepted.m_Velocity;
    ++m_Statistics.m_Publications;
}

void ContinuumDynamicsParticipant::Reset()
{
    m_Prepared.reset();
    m_PreparationId = 0;
    m_Output.reset();
    m_Stamp = {};
    m_Report = {};
    m_Statistics = {};
}

bool ContinuumDynamicsParticipant::IsPrepared() const
{
    return m_Prepared.has_value();
}

bool ContinuumDynamicsParticipant::IsRegistered() const
{
    return m_pWorld != nullptr;
}

const LinearElasticDynamicsState* ContinuumDynamicsParticipant::GetAcceptedState() const
{
    return m_Prepared.has_value() ? &m_Prepared->m_Accepted : nullptr;
}

const ContinuumDynamicsStamp& ContinuumDynamicsParticipant::GetStamp() const
{
    return m_Stamp;
}

const ContinuumDynamicsOutput* ContinuumDynamicsParticipant::GetOutput() const
{
    return m_Output.has_value() ? &*m_Output : nullptr;
}

const ContinuumStepReport& ContinuumDynamicsParticipant::GetLastReport() const
{
    return m_Report;
}

const ContinuumDynamicsStatistics& ContinuumDynamicsParticipant::GetStatistics() const
{
    return m_Statistics;
}

ContinuumResult<ContinuumDynamicsParticipant::Prepared> ContinuumDynamicsParticipant::MakePrepared(
    const ContinuumDynamicsDefinition& definition, std::span<const double> load, std::span<const double> displacement,
    std::span<const double> velocity)
{
    if (std::isfinite(definition.m_Material.m_Lambda) == false || std::isfinite(definition.m_Material.m_Mu) == false
        || definition.m_Material.m_Mu <= 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvalidMaterial);
    }
    if (std::isfinite(definition.m_ResidualTolerance) == false || definition.m_ResidualTolerance <= 0.0)
    {
        return MakeContinuumError(ContinuumStatus::InvalidArgument);
    }
    auto stiffness = AssembleLinearElasticStiffness(definition.m_RestPositions, definition.m_Cells, definition.m_Material);
    if (stiffness.HasValue() == false)
    {
        return ContinuumFailure{stiffness.GetError()};
    }
    const auto mass = ComputeContinuumMass(definition.m_RestPositions, definition.m_Cells, definition.m_Density);
    if (mass.HasValue() == false)
    {
        return ContinuumFailure{mass.GetError()};
    }
    auto system = PrepareLinearElasticNewmark(*stiffness, mass->m_NodeMass, definition.m_Conditions, definition.m_TimeStep);
    if (system.HasValue() == false)
    {
        return ContinuumFailure{system.GetError()};
    }
    auto state = InitializeLinearElasticDynamics(*stiffness, *system, load, displacement, velocity);
    if (state.HasValue() == false)
    {
        return ContinuumFailure{state.GetError()};
    }
    LinearElasticDynamicsState candidate = *state;
    return Prepared{{definition.m_RestPositions.begin(), definition.m_RestPositions.end()},
                    std::move(*stiffness),
                    std::move(*system),
                    definition.m_Solve,
                    definition.m_ResidualTolerance,
                    std::move(*state),
                    std::move(candidate),
                    {load.begin(), load.end()},
                    {load.begin(), load.end()}};
}

ContinuumStepOutcome ContinuumDynamicsParticipant::Reject(ContinuumStepOutcome outcome)
{
    m_Report.m_Outcome = outcome;
    ++m_Statistics.m_RejectedSteps;
    return outcome;
}
}
