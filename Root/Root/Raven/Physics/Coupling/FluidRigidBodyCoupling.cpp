#include "Raven/Physics/Coupling/FluidRigidBodyCoupling.h"

#include <algorithm>

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Coupling/FluidRigidBodyKernel.h"
#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
namespace
{
// SceneのComponentを、流体との応答の計算へ渡します。力積はPhysicsWorldの公開関数で加えるため、
// 破棄済みEntityと無効化した重心モードの判定は、他の利用側と同じになります。
class SceneFluidBody
{
public:
    SceneFluidBody(Scene& scene, PhysicsWorld& physicsWorld, Entity entity, const TransformComponent& transform,
        const RigidBodyComponent& rigidBody, const ColliderComponent& collider)
        : m_Scene(scene), m_PhysicsWorld(physicsWorld), m_Entity(entity), m_Transform(transform),
        m_RigidBody(rigidBody), m_Collider(collider)
    {
    }

    ShapePose GetPose() const { return MakeShapePose(m_Transform); }
    const RigidBodyShape& GetShape() const { return m_Collider; }
    float GetRestitution() const { return m_Collider.Restitution; }
    float GetInverseMass() const { return m_RigidBody.InverseMass; }
    math::Vec3 GetLinearVelocity() const { return m_RigidBody.LinearVelocity; }
    math::Vec3 GetAngularVelocity() const { return m_RigidBody.AngularVelocity; }
    math::Vec3 GetCenterOfMass() const { return GetWorldCenterOfMass(&m_RigidBody, m_Transform, &m_Collider); }
    math::Mat3 GetWorldInverseInertia() const
    {
        return ComputeWorldInverseInertia(&m_Transform, &m_RigidBody, &m_Collider);
    }
    math::Vec3 GetGravity() const { return m_PhysicsWorld.GetGravity(); }

    void AddImpulseAtPoint(const math::Vec3& impulse, const math::Vec3& worldPoint)
    {
        m_PhysicsWorld.AddImpulseAtPoint(m_Scene, m_Entity, impulse, worldPoint);
    }
    void AddAngularImpulse(const math::Vec3& angularImpulse)
    {
        m_PhysicsWorld.AddAngularImpulse(m_Scene, m_Entity, angularImpulse);
    }

    RigidBodyImpulseSample BeginSample() const { return BeginRigidBodyImpulse(m_Scene, m_Entity.GetHandle()); }
    void EndSample(RigidBodyImpulseSample& sample) const { EndRigidBodyImpulse(m_Scene, sample); }

private:
    Scene& m_Scene;
    PhysicsWorld& m_PhysicsWorld;
    Entity m_Entity;
    const TransformComponent& m_Transform;
    const RigidBodyComponent& m_RigidBody;
    const ColliderComponent& m_Collider;
};
}

FluidRigidBodyCoupling::FluidRigidBodyCoupling(
    const FluidRigidBodyCouplingSettings& settings)
{
    SetSettings(settings);
}

void FluidRigidBodyCoupling::SetSettings(
    const FluidRigidBodyCouplingSettings& settings)
{
    m_Settings = ClampFluidCouplingSettings(settings);
}

void FluidRigidBodyCoupling::ResolveScene(
    Scene& scene,
    PhysicsWorld& physicsWorld,
    std::vector<FluidParticle>& particles,
    float deltaTime)
{
    RAVEN_PROFILE_SCOPE("Physics.Fluid.RigidBodyCoupling");
    m_LastStatistics = {};

    if (particles.empty())
    {
        return;
    }

    const float safeDeltaTime = std::max(0.0f, deltaTime);

    for (auto [entity, transform, rigidBody, collider]
        : scene.View<TransformComponent, RigidBodyComponent, ColliderComponent>())
    {
        if (rigidBody.Type != BodyType::Dynamic || rigidBody.InverseMass <= 0.0f)
        {
            continue;
        }
        if (collider.IsTrigger || rigidBody.IsCenterOfMassBlocked()
            || (UsesShapeCenter(&rigidBody) && physicsWorld.IsCenterOfMassBodyAvailable(scene, entity, &rigidBody) == false))
        {
            continue;
        }
        if (collider.Type != ColliderType::Sphere && collider.Type != ColliderType::Box)
        {
            continue;
        }

        SceneFluidBody body(scene, physicsWorld, entity, transform, rigidBody, collider);
        ResolveFluidParticlesAgainstBody(
            { m_Settings, m_LastStatistics, m_pExchangeLog, safeDeltaTime }, particles, body);
    }

    CPUProfiler& profiler = CPUProfiler::Get();
    profiler.AddCounter("Physics.Fluid.RigidBody.DynamicBodyCount", static_cast<double>(m_LastStatistics.DynamicBodyCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.CandidatePairCount", static_cast<double>(m_LastStatistics.CandidatePairCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.BroadPhaseRejectedPairCount", static_cast<double>(m_LastStatistics.BroadPhaseRejectedPairCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.ResolvedContactCount", static_cast<double>(m_LastStatistics.ResolvedContactCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.AppliedImpulseCount", static_cast<double>(m_LastStatistics.AppliedImpulseCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.AppliedDragImpulseCount", static_cast<double>(m_LastStatistics.AppliedDragImpulseCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.AppliedPressureImpulseCount", static_cast<double>(m_LastStatistics.AppliedPressureImpulseCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.AppliedBuoyancyImpulseCount", static_cast<double>(m_LastStatistics.AppliedBuoyancyImpulseCount));
    profiler.AddCounter("Physics.Fluid.RigidBody.TotalNormalImpulse", static_cast<double>(m_LastStatistics.TotalNormalImpulse));
    profiler.AddCounter("Physics.Fluid.RigidBody.TotalDragImpulse", static_cast<double>(m_LastStatistics.TotalDragImpulse));
    profiler.AddCounter("Physics.Fluid.RigidBody.TotalPressureImpulse", static_cast<double>(m_LastStatistics.TotalPressureImpulse));
    profiler.AddCounter("Physics.Fluid.RigidBody.TotalBuoyancyImpulse", static_cast<double>(m_LastStatistics.TotalBuoyancyImpulse));
    profiler.AddCounter("Physics.Fluid.RigidBody.TotalDisplacedFluidMass", static_cast<double>(m_LastStatistics.TotalDisplacedFluidMass));
}

bool FluidRigidBodyCoupling::ResolveParticleAgainstRigidBody(
    Scene& scene,
    PhysicsWorld& physicsWorld,
    Entity entity,
    FluidParticle& particle,
    const TransformComponent& transform,
    RigidBodyComponent& rigidBody,
    const ColliderComponent& collider,
    float deltaTime)
{
    if (rigidBody.Type != BodyType::Dynamic || rigidBody.InverseMass <= 0.0f)
    {
        return false;
    }

    if (collider.IsTrigger == true)
    {
        return false;
    }
    SceneFluidBody body(scene, physicsWorld, entity, transform, rigidBody, collider);
    return ResolveFluidParticleAgainstBody(
        { m_Settings, m_LastStatistics, m_pExchangeLog, deltaTime }, particle, body);
}

} // namespace Raven::ph
