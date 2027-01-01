#include "Raven/Physics/Standalone/SimulationWorld.h"

#include <algorithm>
#include <cmath>

#include "Raven/Physics/Fluid/FluidCouplingBinding.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"

namespace Raven::ph
{
namespace
{
// 参加者が例外を投げても、Step中の印を残さない。
class StepScope
{
public:
    explicit StepScope(bool& isStepping) : m_IsStepping(isStepping)
    {
        m_IsStepping = true;
    }
    ~StepScope()
    {
        m_IsStepping = false;
    }
    StepScope(const StepScope&) = delete;
    StepScope& operator=(const StepScope&) = delete;

private:
    bool& m_IsStepping;
};

// 接触から作った1 Stepだけの熱接触を、例外で抜けた場合も残さない。
class TransientThermalContacts
{
public:
    explicit TransientThermalContacts(ThermalWorld& world) : m_World(world), m_Count(world.GetContactCount())
    {
    }
    ~TransientThermalContacts()
    {
        m_World.TruncateContacts(m_Count);
    }
    TransientThermalContacts(const TransientThermalContacts&) = delete;
    TransientThermalContacts& operator=(const TransientThermalContacts&) = delete;

private:
    ThermalWorld& m_World;
    std::size_t m_Count;
};

bool IsPositiveFinite(float value)
{
    return std::isfinite(value) && value > 0.0f;
}
}

bool SimulationWorld::RegisterFluid(FluidSimulationParticipant& participant)
{
    if (m_IsStepping == true)
    {
        return false;
    }
    FluidCouplingBinding* pBinding = participant.GetFluidCouplingBinding();
    for (const FluidEntry& entry : m_Fluids)
    {
        // 同じ粒子配列を2回解決すると、位置の補正と力積が二重に働きます。
        const bool isSameParticles = pBinding != nullptr && pBinding->Particles != nullptr
            && entry.m_pBinding != nullptr && entry.m_pBinding->Particles == pBinding->Particles;
        if (entry.m_pParticipant == &participant || isSameParticles == true)
        {
            return false;
        }
    }
    m_Fluids.push_back({&participant, pBinding});
    return true;
}

bool SimulationWorld::UnregisterFluid(FluidSimulationParticipant& participant)
{
    if (m_IsStepping == true)
    {
        return false;
    }
    return std::erase_if(m_Fluids, [&participant](const FluidEntry& entry)
    {
        return entry.m_pParticipant == &participant;
    }) != 0;
}

bool SimulationWorld::SetFluidExchangeLog(FluidRigidBodyExchangeLog* pLog)
{
    if (m_IsStepping == true)
    {
        return false;
    }
    m_pFluidLog = pLog;
    return true;
}

std::vector<SimulationWorld::ThermalLink>::iterator SimulationWorld::FindLinkPosition(std::uint32_t bodyIndex)
{
    return std::lower_bound(m_ThermalLinks.begin(), m_ThermalLinks.end(), bodyIndex,
        [](const ThermalLink& link, std::uint32_t index) { return link.m_Id.Index < index; });
}

const SimulationWorld::ThermalLink* SimulationWorld::FindLink(RigidBodyId id)
{
    const auto iterator = FindLinkPosition(id.Index);
    return iterator != m_ThermalLinks.end() && iterator->m_Id == id ? &*iterator : nullptr;
}

bool SimulationWorld::SetRigidThermalBody(RigidBodyId id, ThermalBody& thermalBody,
    const RigidThermalContactSettings& settings)
{
    if (m_IsStepping == true || m_RigidBodyWorld.IsAlive(id) == false
        || m_ThermalWorld.ContainsBody(thermalBody) == false
        || IsPositiveFinite(settings.NominalContactAreaPerPoint) == false
        || IsPositiveFinite(settings.ConductionDistance) == false
        || std::isfinite(settings.ConductivityScale) == false || settings.ConductivityScale < 0.0f)
    {
        return false;
    }
    const auto iterator = FindLinkPosition(id.Index);
    const ThermalLink link{id, &thermalBody, settings};
    if (iterator != m_ThermalLinks.end() && iterator->m_Id.Index == id.Index)
    {
        // 番号が同じ以前の世代の対応も、ここで置き換わります。
        *iterator = link;
    }
    else
    {
        m_ThermalLinks.insert(iterator, link);
    }
    return true;
}

bool SimulationWorld::RemoveRigidThermalBody(RigidBodyId id)
{
    if (m_IsStepping == true || FindLink(id) == nullptr)
    {
        return false;
    }
    m_ThermalLinks.erase(FindLinkPosition(id.Index));
    return true;
}

SimulationStepResult SimulationWorld::Step(float fixedDeltaTime)
{
    if (m_IsStepping == true)
    {
        return SimulationStepResult::Reentrant;
    }
    if (m_IsFaulted == true)
    {
        return SimulationStepResult::Faulted;
    }
    const double stepEnd = m_SimulatedTime + fixedDeltaTime;
    if (IsPositiveFinite(fixedDeltaTime) == false || stepEnd <= m_SimulatedTime)
    {
        return SimulationStepResult::InvalidTimeStep;
    }

    const StepScope scope(m_IsStepping);
    SimulationStepStatistics statistics;
    const SimulationStepResult result = StepDomains(fixedDeltaTime, statistics);
    if (result == SimulationStepResult::Completed)
    {
        m_IsFaulted = false;
        m_SimulatedTime = stepEnd;
        ++m_Tick;
        m_LastStatistics = statistics;
    }
    return result;
}

SimulationStepResult SimulationWorld::StepDomains(float fixedDeltaTime, SimulationStepStatistics& statistics)
{
    const std::uint64_t rigidStep = m_RigidBodyWorld.GetStepCount() + 1;
    switch (m_RigidBodyWorld.Step(fixedDeltaTime))
    {
    case RigidBodyStepResult::Completed:
        break;
    case RigidBodyStepResult::Reentrant:
        return SimulationStepResult::Reentrant;
    case RigidBodyStepResult::InvalidTimeStep:
        return SimulationStepResult::InvalidTimeStep;
    default:
        return SimulationStepResult::RigidBodyFailed;
    }

    // ここから先は剛体が進んでいる。最後まで終わるまで失敗として扱い、例外で抜けた場合も完了と誤認させない。
    m_IsFaulted = true;
    if (m_pFluidLog != nullptr)
    {
        // 流体の計算で失敗した場合にも、前のStepの完了した記録を、このStepの記録として読ませない。
        m_pFluidLog->BeginStep();
    }

    for (const FluidEntry& entry : m_Fluids)
    {
        entry.m_pParticipant->SimulateFluid(fixedDeltaTime);
    }
    if (m_RigidBodyWorld.GetStepCount() != rigidStep)
    {
        return SimulationStepResult::UnexpectedRigidStep;
    }
    // 1つでも異常があれば、どの流体の交換も始めない。
    for (const FluidEntry& entry : m_Fluids)
    {
        if (entry.m_pBinding != nullptr && entry.m_pBinding->Particles != nullptr
            && HasFiniteFluidParticles(*entry.m_pBinding->Particles) == false)
        {
            return SimulationStepResult::FluidFailed;
        }
    }

    m_FluidCoupling.ResetStatistics();
    for (const FluidEntry& entry : m_Fluids)
    {
        if (entry.m_pBinding != nullptr
            && m_FluidCoupling.Resolve(m_RigidBodyWorld, *entry.m_pBinding, fixedDeltaTime, m_pFluidLog) == false)
        {
            return SimulationStepResult::CouplingFailed;
        }
    }
    if (m_pFluidLog != nullptr)
    {
        m_pFluidLog->CompleteStep();
    }
    statistics.FluidStatic = m_FluidCoupling.GetStaticStatistics();
    statistics.FluidRigidBody = m_FluidCoupling.GetRigidBodyStatistics();

    return StepThermal(fixedDeltaTime, statistics) ? SimulationStepResult::Completed
        : SimulationStepResult::ThermalFailed;
}

bool SimulationWorld::StepThermal(float fixedDeltaTime, SimulationStepStatistics& statistics)
{
    // 破棄された剛体と、熱の登録を外した物体の対応を先に外す。物体は既に破棄されている場合があるため、
    // ポインタの先は読まずに登録の有無だけを調べる。
    std::erase_if(m_ThermalLinks, [this](const ThermalLink& link)
    {
        return m_RigidBodyWorld.IsAlive(link.m_Id) == false || m_ThermalWorld.ContainsBody(*link.m_pBody) == false;
    });

    // 接触から作る熱接触はこのStepだけで有効。利用側が登録した熱接触は残す。
    const TransientThermalContacts transientContacts(m_ThermalWorld);
    for (const RigidBodyContact& contact : m_RigidBodyWorld.GetContacts())
    {
        if (contact.IsTrigger == true)
        {
            continue;
        }
        const ThermalLink* pA = FindLink(contact.A);
        const ThermalLink* pB = FindLink(contact.B);
        if (pA != nullptr && pB != nullptr
            && AppendRigidThermalContact(m_ThermalWorld, {*pA->m_pBody, pA->m_Settings},
                {*pB->m_pBody, pB->m_Settings}, contact.PointCount) == true)
        {
            ++statistics.RigidThermalContactCount;
        }
    }
    m_ThermalWorld.Step(fixedDeltaTime);

    const std::vector<ThermalBody*>& bodies = m_ThermalWorld.GetRegisteredBodies();
    return std::all_of(bodies.begin(), bodies.end(), [](const ThermalBody* pBody)
    {
        return std::isfinite(pBody->Temperature) && std::isfinite(pBody->MeltFraction);
    });
}

SimulationAdvanceResult SimulationWorld::Advance(float elapsedSeconds, float fixedDeltaTime, std::uint32_t maximumSteps)
{
    SimulationAdvanceResult result;
    if (m_IsStepping == true)
    {
        result.Result = SimulationStepResult::Reentrant;
        return result;
    }
    if (m_IsFaulted == true)
    {
        result.Result = SimulationStepResult::Faulted;
        return result;
    }
    if (std::isfinite(elapsedSeconds) == false || elapsedSeconds < 0.0f || IsPositiveFinite(fixedDeltaTime) == false)
    {
        result.Result = SimulationStepResult::InvalidTimeStep;
        return result;
    }

    const double stepSeconds = fixedDeltaTime;
    m_PendingSeconds += elapsedSeconds;
    while (m_PendingSeconds >= stepSeconds && result.CompletedSteps < maximumSteps)
    {
        result.Result = Step(fixedDeltaTime);
        if (result.Result != SimulationStepResult::Completed)
        {
            return result;
        }
        m_PendingSeconds -= stepSeconds;
        ++result.CompletedSteps;
    }
    if (m_PendingSeconds >= stepSeconds)
    {
        // 遅れをすべて持ち越すと、追い付くための計算が次の遅れを作る。Sceneの固定Stepと同じく整数Step分を捨てる。
        const double remainder = std::fmod(m_PendingSeconds, stepSeconds);
        result.DroppedSeconds = m_PendingSeconds - remainder;
        m_PendingSeconds = remainder;
    }
    return result;
}

void SimulationWorld::SynchronizeOutputs()
{
    if (m_IsStepping == true)
    {
        return;
    }
    for (const FluidEntry& entry : m_Fluids)
    {
        entry.m_pParticipant->SynchronizeFluidOutput();
    }
}

bool SimulationWorld::ClearFault()
{
    if (m_IsStepping == true || m_IsFaulted == false)
    {
        return false;
    }
    m_IsFaulted = false;
    return true;
}

} // namespace Raven::ph
