#include "Raven/Physics/PhysicsWorldState.h"

#include <type_traits>
#include <utility>

namespace Raven::ph
{

void PhysicsWorldState::CopyFrom(const PhysicsSimulationWorld& world)
{
    const PhysicsWorld& rigidWorld = world.m_RigidBodyWorld;
    m_GravityField = rigidWorld.m_GravityField;
    m_BroadPhase = rigidWorld.m_BroadPhase;
    m_Manifolds = rigidWorld.m_Manifolds;
    m_JointVelocityConstraints = rigidWorld.m_JointVelocityConstraints;
    m_CenterOfMassBodies = rigidWorld.m_CenterOfMassBodies;
    m_SimulationTick = world.m_SimulationTick;
    m_SimulationTimeSeconds = world.m_SimulationTimeSeconds;
}

void PhysicsWorldState::SwapWith(PhysicsSimulationWorld& world) noexcept
{
    static_assert(std::is_nothrow_swappable_v<UniformGravityField>);
    PhysicsWorld& rigidWorld = world.m_RigidBodyWorld;
    std::swap(m_GravityField, rigidWorld.m_GravityField);
    m_BroadPhase.Swap(rigidWorld.m_BroadPhase);
    m_Manifolds.swap(rigidWorld.m_Manifolds);
    // 捨てた未来の接触を残さないため、空にします。次のStepはm_Manifoldsから作り直します。
    rigidWorld.m_PreviousManifolds.clear();
    m_JointVelocityConstraints.swap(rigidWorld.m_JointVelocityConstraints);
    m_CenterOfMassBodies.swap(rigidWorld.m_CenterOfMassBodies);
    std::swap(m_SimulationTick, world.m_SimulationTick);
    std::swap(m_SimulationTimeSeconds, world.m_SimulationTimeSeconds);
    // 捨てた未来のDeformerへの参照を残しません。次のMeshDeformationSystem::Update()が登録し直します。
    world.m_SoftBodyWorld.Clear();
    world.m_RigidSoftSphereColliderBindings.clear();
}

std::size_t PhysicsWorldState::GetAllocatedBytes() const
{
    return m_BroadPhase.GetAllocatedBytes() + m_Manifolds.capacity() * sizeof(ContactManifold)
        + m_JointVelocityConstraints.capacity() * sizeof(JointVelocityConstraint)
        + m_CenterOfMassBodies.capacity() * sizeof(PhysicsWorld::CenterOfMassEnrollment);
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
    if (world.m_ContinuumWorld.GetParticipantCount() > 0u)
    {
        return "Continuum";
    }
    if (world.m_ElectromagneticSystem.GetRegisteredElectricFieldCount() > 0u
        || world.m_ElectromagneticSystem.GetRegisteredMagneticFieldCount() > 0u
        || world.m_CelestialDipoleMagneticFieldBindings.empty() == false)
    {
        return "Electromagnetism";
    }
    if (world.m_GridThermalCoupling != nullptr || world.m_ThermalWorld.GetRegisteredBodyCount() > 0u
        || world.m_ThermalWorld.GetTemperatureFieldRegistry().GetRegisteredFieldCount() > 0u)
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
