#include "Raven/Physics/Coupling/FluidRigidBodyKernel.h"

namespace Raven::ph
{
namespace
{
constexpr float MinimumParticleRadius = 0.0f;
}

namespace detail
{
float ComputeDirectionalEffectiveInverseMass(
    float particleInverseMass,
    float bodyInverseMass,
    const math::Mat3& bodyInverseInertia,
    const math::Vec3& leverArm,
    const math::Vec3& direction)
{
    const math::Vec3 angularResponse = bodyInverseInertia
        * math::Vec3::Cross(leverArm, direction);
    const float rotationalInverseMass = math::Vec3::Dot(
        math::Vec3::Cross(angularResponse, leverArm),
        direction);
    return particleInverseMass
        + bodyInverseMass
        + std::max(0.0f, rotationalInverseMass);
}

float ComputeDisplacedFluidFraction(float penetrationDepth, float particleRadius)
{
    if (particleRadius <= math::Epsilon)
    {
        return 0.0f;
    }

    // Collider表面を局所平面とみなし、Particle Sphereが表面へどれだけ入り込んだかを
    // 0..1の排除率へ変換します。接触開始で0、Particle中心が表面上で0.5、
    // 中心が半径分Collider内部へ入った状態で1となるため、部分浸水を連続的に扱えます。
    return std::clamp(penetrationDepth / (2.0f * particleRadius), 0.0f, 1.0f);
}
}

FluidRigidBodyCouplingSettings ClampFluidCouplingSettings(const FluidRigidBodyCouplingSettings& settings)
{
    FluidRigidBodyCouplingSettings result = settings;
    result.ParticleRadius = std::max(MinimumParticleRadius, settings.ParticleRadius);
    result.Restitution = std::clamp(settings.Restitution, 0.0f, 1.0f);
    result.DragCoefficient = std::clamp(settings.DragCoefficient, 0.0f, 1.0f);
    result.PressureReactionCoefficient = std::max(0.0f, settings.PressureReactionCoefficient);
    result.BuoyancyCoefficient = std::max(0.0f, settings.BuoyancyCoefficient);
    return result;
}

FluidStaticColliderCouplingSettings ClampFluidCouplingSettings(const FluidStaticColliderCouplingSettings& settings)
{
    FluidStaticColliderCouplingSettings result = settings;
    result.ParticleRadius = std::max(MinimumParticleRadius, settings.ParticleRadius);
    result.Restitution = std::clamp(settings.Restitution, 0.0f, 1.0f);
    return result;
}

void RecordFluidStaticExchange(FluidRigidBodyExchangeLog* pLog, ExchangeBodyId bodyId,
    const FluidParticle& particle, const FluidParticleMotion& before)
{
    if (pLog == nullptr)
    {
        return;
    }
    FluidExchangeSample sample;
    sample.m_Kind = FluidExchangeKind::StaticCollider;
    sample.m_pParticle = &particle;
    sample.m_ParticleMass = std::max(0.0f, particle.Mass);
    sample.m_Before = before;
    sample.m_After = {particle.Position, particle.Velocity};
    sample.m_Rigid.m_Body = bodyId;
    pLog->Record(sample);
}

void ResolveFluidStaticVelocity(FluidParticle& particle, const math::Vec3& outwardNormal,
    float particleRestitution, float colliderRestitution)
{
    const float normalVelocity = math::Vec3::Dot(particle.Velocity, outwardNormal);
    if (normalVelocity >= 0.0f)
    {
        return;
    }

    const float restitution = std::min(
        particleRestitution,
        std::clamp(colliderRestitution, 0.0f, 1.0f));
    particle.Velocity -= outwardNormal * ((1.0f + restitution) * normalVelocity);
}

bool ResolveFluidParticleAgainstStaticShape(const FluidStaticColliderCouplingSettings& settings,
    FluidParticle& particle, const ShapePose& pose, const RigidBodyShape& shape, float colliderRestitution)
{
    FluidColliderContact contact{};
    if (GenerateFluidParticleColliderContact(particle, settings.ParticleRadius, pose, shape, contact) == false)
    {
        return false;
    }

    // Static側は動かないため、位置補正量をFluid Particleへ全量適用します。
    particle.Position = contact.CorrectedParticlePosition;
    ResolveFluidStaticVelocity(particle, contact.Normal, settings.Restitution, colliderRestitution);
    return true;
}

void ResolveFluidParticlesAgainstStaticShape(const FluidStaticKernelContext& context,
    std::span<FluidParticle> particles, const ShapePose& pose, const RigidBodyShape& shape,
    float colliderRestitution, ExchangeBodyId bodyId)
{
    FluidStaticColliderCouplingStatistics& statistics = context.Statistics;
    ++statistics.SupportedColliderCount;
    FluidColliderBroadPhaseBounds broadPhaseBounds{};
    if (ComputeFluidColliderBroadPhaseBounds(context.Settings.ParticleRadius, pose, shape, broadPhaseBounds) == false)
    {
        return;
    }

    for (FluidParticle& particle : particles)
    {
        ++statistics.CandidatePairCount;
        if (broadPhaseBounds.Contains(particle.Position) == false)
        {
            ++statistics.BroadPhaseRejectedPairCount;
            continue;
        }
        const FluidParticleMotion before{particle.Position, particle.Velocity};
        if (ResolveFluidParticleAgainstStaticShape(context.Settings, particle, pose, shape, colliderRestitution) == true)
        {
            RecordFluidStaticExchange(context.pExchangeLog, bodyId, particle, before);
            ++statistics.ResolvedContactCount;
        }
    }
}

} // namespace Raven::ph
