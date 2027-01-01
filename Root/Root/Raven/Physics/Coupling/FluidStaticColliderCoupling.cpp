#include "Raven/Physics/Coupling/FluidStaticColliderCoupling.h"

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/StaticSDFCollider.h"
#include "Raven/Physics/Coupling/FluidRigidBodyKernel.h"
#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
FluidStaticColliderCoupling::FluidStaticColliderCoupling(
    const FluidStaticColliderCouplingSettings& settings)
{
    SetSettings(settings);
}

void FluidStaticColliderCoupling::SetSettings(
    const FluidStaticColliderCouplingSettings& settings)
{
    m_Settings = ClampFluidCouplingSettings(settings);
}

void FluidStaticColliderCoupling::ResolveScene(
    Scene& scene,
    std::vector<FluidParticle>& particles)
{
    RAVEN_PROFILE_SCOPE("Physics.Fluid.StaticColliderCoupling");
    m_LastStatistics = {};

    if (particles.empty())
    {
        return;
    }

    for (auto [entity, transform, collider] : scene.View<TransformComponent, ColliderComponent>())
    {
        if (collider.IsTrigger)
        {
            continue;
        }

        if (collider.Type != ColliderType::Sphere && collider.Type != ColliderType::Box)
        {
            continue;
        }

        const RigidBodyComponent* rigidBody =
            scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
        if (rigidBody != nullptr && rigidBody->Type != BodyType::Static)
        {
            // Dynamic / Kinematicは双方向Coupling側で扱います。
            continue;
        }

        ResolveFluidParticlesAgainstStaticShape({ m_Settings, m_LastStatistics, m_pExchangeLog }, particles,
            MakeShapePose(transform), collider, collider.Restitution, ToExchangeBodyId(entity.GetHandle()));
    }

    for (auto [entity, boundary] : scene.View<StaticSDFColliderComponent>())
    {
        const auto* body = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
        if (boundary.Boundary == nullptr || (body != nullptr && body->Type != BodyType::Static))
        {
            continue;
        }
        ++m_LastStatistics.SupportedColliderCount;
        for (auto& particle : particles)
        {
            ++m_LastStatistics.CandidatePairCount;
            SDFSphereContact contact{};
            if (GenerateSDFSphereContact(*boundary.Boundary, particle.Position, m_Settings.ParticleRadius, contact))
            {
                const FluidParticleMotion before{particle.Position, particle.Velocity};
                particle.Position += contact.OutwardNormal * contact.Penetration;
                ResolveFluidStaticVelocity(
                    particle, contact.OutwardNormal, m_Settings.Restitution, boundary.Restitution);
                RecordFluidStaticExchange(m_pExchangeLog, ToExchangeBodyId(entity.GetHandle()), particle, before);
                ++m_LastStatistics.ResolvedContactCount;
            }
        }
    }

    CPUProfiler& profiler = CPUProfiler::Get();
    profiler.AddCounter(
        "Physics.Fluid.StaticCollider.SupportedColliderCount",
        static_cast<double>(m_LastStatistics.SupportedColliderCount));
    profiler.AddCounter(
        "Physics.Fluid.StaticCollider.CandidatePairCount",
        static_cast<double>(m_LastStatistics.CandidatePairCount));
    profiler.AddCounter(
        "Physics.Fluid.StaticCollider.BroadPhaseRejectedPairCount",
        static_cast<double>(m_LastStatistics.BroadPhaseRejectedPairCount));
    profiler.AddCounter(
        "Physics.Fluid.StaticCollider.ResolvedContactCount",
        static_cast<double>(m_LastStatistics.ResolvedContactCount));
}

bool FluidStaticColliderCoupling::ResolveParticleAgainstCollider(
    FluidParticle& particle,
    const TransformComponent& transform,
    const ColliderComponent& collider) const
{
    if (collider.IsTrigger == true)
    {
        return false;
    }
    return ResolveFluidParticleAgainstStaticShape(
        m_Settings, particle, MakeShapePose(transform), collider, collider.Restitution);
}

} // namespace Raven::ph
