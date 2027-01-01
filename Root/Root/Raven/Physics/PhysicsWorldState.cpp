#include "Raven/Physics/PhysicsWorldState.h"

#include <algorithm>
#include <type_traits>
#include <utility>

namespace Raven::ph
{

void PhysicsWorldState::CopyFrom(const PhysicsSimulationWorld& world)
{
    const PhysicsWorld& rigidWorld = world.m_RigidBodyWorld;
    m_GravityField = rigidWorld.m_GravityField;
    m_ShouldWakeAllBodies = rigidWorld.m_ShouldWakeAllBodies;
    m_BroadPhase = rigidWorld.m_BroadPhase;
    m_Manifolds = rigidWorld.m_Manifolds;
    m_JointVelocityConstraints = rigidWorld.m_JointVelocityConstraints;
    m_CenterOfMassBodies = rigidWorld.m_CenterOfMassBodies;
    world.m_AstroWorld.CaptureRuntimeState(m_AstroState);
    m_IsCoulombUsingBarnesHut = world.m_ElectromagneticSystem.m_AutomaticUsingBarnesHut;
    m_ElectricFields = world.m_ElectromagneticSystem.GetRegisteredElectricFields();
    m_MagneticFields = world.m_ElectromagneticSystem.GetRegisteredMagneticFields();
    m_DipoleBindings = world.m_CelestialDipoleMagneticFieldBindings;
    m_TemperatureFields = world.m_ThermalWorld.GetTemperatureFieldRegistry().GetRegisteredFields();
    if (m_GridThermalCoupling != world.m_GridThermalCoupling)
    {
        // 別のCouplingの写しを再利用せず、使わなくなった熱源への参照も残しません。
        m_GridThermalState = {};
        m_GridThermalCoupling = world.m_GridThermalCoupling;
    }
    if (m_GridThermalCoupling != nullptr)
    {
        m_GridThermalCoupling->CaptureRuntimeState(m_GridThermalState);
    }
    const std::vector<continuum::ContinuumDynamicsParticipant*>& participants = world.m_ContinuumWorld.GetParticipants();
    m_ContinuumRecords.resize(participants.size());
    for (std::size_t index = 0u; index < participants.size(); ++index)
    {
        m_ContinuumRecords[index].pParticipant = participants[index];
        participants[index]->CaptureRuntimeState(m_ContinuumRecords[index].State);
    }
    m_SimulationTick = world.m_SimulationTick;
    m_SimulationTimeSeconds = world.m_SimulationTimeSeconds;
}

void PhysicsWorldState::SwapWith(PhysicsSimulationWorld& world) noexcept
{
    static_assert(std::is_nothrow_swappable_v<UniformGravityField>);
    PhysicsWorld& rigidWorld = world.m_RigidBodyWorld;
    std::swap(m_GravityField, rigidWorld.m_GravityField);
    std::swap(m_ShouldWakeAllBodies, rigidWorld.m_ShouldWakeAllBodies);
    m_BroadPhase.Swap(rigidWorld.m_BroadPhase);
    m_Manifolds.swap(rigidWorld.m_Manifolds);
    // 捨てた未来の接触を残さないため、空にします。次のStepはm_Manifoldsから作り直します。
    rigidWorld.m_PreviousManifolds.clear();
    m_JointVelocityConstraints.swap(rigidWorld.m_JointVelocityConstraints);
    m_CenterOfMassBodies.swap(rigidWorld.m_CenterOfMassBodies);
    world.m_AstroWorld.RestoreRuntimeState(m_AstroState);
    world.m_ElectromagneticSystem.m_AutomaticUsingBarnesHut = m_IsCoulombUsingBarnesHut;
    // 登録はThermalBodyComponentを指すため、Componentを入れ替えた後は無効です。次のStepが登録し直します。
    world.m_ThermalWorld.Clear();
    if (m_GridThermalCoupling != nullptr)
    {
        m_GridThermalCoupling->RestoreRuntimeState(m_GridThermalState);
        // 復元用の作業領域に、熱源などの共有参照を残しません。
        m_GridThermalState = {};
        m_GridThermalCoupling.reset();
    }
    for (ContinuumRecord& record : m_ContinuumRecords)
    {
        record.pParticipant->RestoreRuntimeState(record.State);
    }
    std::swap(m_SimulationTick, world.m_SimulationTick);
    std::swap(m_SimulationTimeSeconds, world.m_SimulationTimeSeconds);
    // 捨てた未来のDeformerへの参照を残しません。次のMeshDeformationSystem::Update()が登録し直します。
    world.m_SoftBodyWorld.Clear();
    world.m_RigidSoftSphereColliderBindings.clear();
}

std::size_t PhysicsWorldState::GetAllocatedBytes() const
{
    std::size_t byteCount = m_BroadPhase.GetAllocatedBytes() + m_Manifolds.capacity() * sizeof(ContactManifold)
        + m_JointVelocityConstraints.capacity() * sizeof(JointVelocityConstraint)
        + m_CenterOfMassBodies.capacity() * sizeof(PhysicsWorld::CenterOfMassEnrollment)
        + m_AstroState.GetAllocatedBytes() + m_GridThermalState.GetAllocatedBytes()
        + m_ElectricFields.capacity() * sizeof(const ElectricField*)
        + m_MagneticFields.capacity() * sizeof(const MagneticField*)
        + m_DipoleBindings.capacity() * sizeof(CelestialDipoleMagneticFieldBinding)
        + m_TemperatureFields.capacity() * sizeof(TemperatureField*)
        + m_ContinuumRecords.capacity() * sizeof(ContinuumRecord);
    for (const ContinuumRecord& record : m_ContinuumRecords)
    {
        byteCount += record.State.GetAllocatedBytes();
    }
    return byteCount;
}

const char* PhysicsWorldState::FindChangedRegistration(const PhysicsSimulationWorld& world) const
{
    const auto isSameBinding = [](const CelestialDipoleMagneticFieldBinding& left,
        const CelestialDipoleMagneticFieldBinding& right)
    {
        return left.SourceEntity == right.SourceEntity && left.TargetField == right.TargetField
            && left.LocalDipoleMoment == right.LocalDipoleMoment;
    };
    if (m_ElectricFields != world.m_ElectromagneticSystem.GetRegisteredElectricFields()
        || m_MagneticFields != world.m_ElectromagneticSystem.GetRegisteredMagneticFields()
        || std::equal(m_DipoleBindings.begin(), m_DipoleBindings.end(),
            world.m_CelestialDipoleMagneticFieldBindings.begin(), world.m_CelestialDipoleMagneticFieldBindings.end(),
            isSameBinding) == false)
    {
        return "Electromagnetism";
    }
    if (m_TemperatureFields != world.m_ThermalWorld.GetTemperatureFieldRegistry().GetRegisteredFields()
        || m_GridThermalCoupling != world.m_GridThermalCoupling)
    {
        return "Thermal";
    }
    const std::vector<continuum::ContinuumDynamicsParticipant*>& participants = world.m_ContinuumWorld.GetParticipants();
    const auto isSameParticipant = [](const ContinuumRecord& record, const continuum::ContinuumDynamicsParticipant* pParticipant)
    {
        return record.pParticipant == pParticipant && pParticipant->CanRestoreRuntimeState(record.State) == true;
    };
    if (std::equal(m_ContinuumRecords.begin(), m_ContinuumRecords.end(), participants.begin(), participants.end(),
        isSameParticipant) == false)
    {
        return "Continuum";
    }
    return nullptr;
}

const char* PhysicsWorldState::FindUnsupportedFeature(const PhysicsSimulationWorld& world)
{
    // Componentから登録した柔体はSceneSnapshotが扱います。それ以外は、値の持ち主がわからないため扱えません。
    if (world.m_SoftBodyWorld.IsRegisteredFromScene() == false
        && (world.m_SoftBodyWorld.GetRegisteredSolverCount() > 0u
            || world.m_SoftBodyWorld.GetRegisteredSimulationParticipantCount() > 0u
            || world.m_RigidSoftSphereColliderBindings.empty() == false))
    {
        return "SoftBody";
    }
    if (world.m_AstroWorld.IsUsingCustomGravitySolver() == true)
    {
        return "Astro";
    }
    // GPUの流速は過去へ戻せないため、温度だけを戻しても同じ結果になりません。
    if (world.m_GridThermalCoupling != nullptr && world.m_GridThermalCoupling->IsUsingGPUFluid() == true)
    {
        return "Thermal";
    }
    // 観測の履歴は時刻が進む前提で記録されるため、途中で過去へ戻すと区間が連続しなくなります。
    if (world.m_Observation.has_value() == true || world.m_pConservationMonitor != nullptr)
    {
        return "ConservationObservation";
    }
    return nullptr;
}

}
