// FluidRigidBodyKernel.hの末尾からincludeする。単独の翻訳単位としてビルドしない。

#include <algorithm>
#include <cmath>

#include "Raven/Math/Math.h"

namespace Raven::ph
{
namespace detail
{
inline constexpr float FluidKernelPi = 3.14159265358979323846f;

// 1回の適用を挟んで両側の状態を読む。物理状態は変更せず、記録先がなければ何もしない。
template <typename TBody>
class FluidExchangeProbe
{
public:
    FluidExchangeProbe(FluidRigidBodyExchangeLog* pLog, const TBody& body, const FluidParticle& particle)
        : m_pLog(pLog), m_Body(body), m_Particle(particle)
    {
    }

    void Begin()
    {
        if (m_pLog != nullptr)
        {
            m_Sample.m_pParticle = &m_Particle;
            m_Sample.m_ParticleMass = std::max(0.0f, m_Particle.Mass);
            m_Sample.m_Before = {m_Particle.Position, m_Particle.Velocity};
            m_Sample.m_Rigid = m_Body.BeginSample();
        }
    }

    void End(FluidExchangeKind kind, const math::Vec3& intendedOnRigid)
    {
        if (m_pLog != nullptr)
        {
            m_Sample.m_Kind = kind;
            m_Sample.m_After = {m_Particle.Position, m_Particle.Velocity};
            m_Sample.m_IntendedOnRigid = intendedOnRigid;
            m_Body.EndSample(m_Sample.m_Rigid);
            m_pLog->Record(m_Sample);
        }
    }

private:
    FluidRigidBodyExchangeLog* m_pLog;
    const TBody& m_Body;
    const FluidParticle& m_Particle;
    FluidExchangeSample m_Sample;
};
}

template <typename TBody>
bool ResolveFluidParticleAgainstBody(const FluidRigidBodyKernelContext& context, FluidParticle& particle, TBody& body)
{
    const FluidRigidBodyCouplingSettings& settings = context.Settings;
    FluidRigidBodyCouplingStatistics& statistics = context.Statistics;

    FluidColliderContact contact{};
    if (GenerateFluidParticleColliderContact(
        particle,
        settings.ParticleRadius,
        body.GetPose(),
        body.GetShape(),
        contact) == false)
    {
        return false;
    }

    // Position correction前のPenetrationDepthをBuoyancyの部分排除率へ利用します。
    // 補正後はParticle中心がCollider外へ移動するため、この値を後から再構築しないことが重要です。
    const float displacedFluidFraction = detail::ComputeDisplacedFluidFraction(
        contact.PenetrationDepth,
        settings.ParticleRadius);

    // Position correctionはParticle側だけへ適用し、RigidBody Transformは既存Contact Solverへ任せます。
    // 速度を持つParticleを動かすと角運動量が Δx × mv だけ変わるため、逆向きの角ImpulseをRigidBodyへ返します。
    const float particleMass = std::max(0.0f, particle.Mass);
    const math::Vec3 correction = contact.CorrectedParticlePosition - particle.Position;
    const math::Vec3 angularImpulseOnBody = -math::Vec3::Cross(correction, particle.Velocity * particleMass);
    detail::FluidExchangeProbe<TBody> probe(context.pExchangeLog, body, particle);
    probe.Begin();
    particle.Position = contact.CorrectedParticlePosition;
    body.AddAngularImpulse(angularImpulseOnBody);
    probe.End(FluidExchangeKind::PositionCorrection, {});

    if (particleMass <= math::Epsilon)
    {
        return true;
    }

    const float particleInverseMass = 1.0f / particleMass;
    // ParticleはImpulseを中心で受けるため、RigidBodyにも同じ点へ加えます。表面の接触点へ加えると、
    // 半径の分だけ腕が異なり、接線方向のImpulseで角運動量が一致しません。
    const math::Vec3 impulsePoint = particle.Position;
    const math::Vec3 leverArm = impulsePoint - body.GetCenterOfMass();
    const math::Mat3 bodyInverseInertia = body.GetWorldInverseInertia();

    // ------------------------------------------------------------------------
    // Normal collision impulse
    // ------------------------------------------------------------------------
    math::Vec3 bodyPointVelocity = body.GetLinearVelocity()
        + math::Vec3::Cross(body.GetAngularVelocity(), leverArm);
    math::Vec3 relativeVelocity = particle.Velocity - bodyPointVelocity;
    const float relativeNormalVelocity = math::Vec3::Dot(relativeVelocity, contact.Normal);

    if (relativeNormalVelocity < 0.0f)
    {
        const float normalEffectiveInverseMass = detail::ComputeDirectionalEffectiveInverseMass(
            particleInverseMass,
            body.GetInverseMass(),
            bodyInverseInertia,
            leverArm,
            contact.Normal);
        if (normalEffectiveInverseMass > math::Epsilon)
        {
            const float restitution = std::min(
                settings.Restitution,
                std::clamp(body.GetRestitution(), 0.0f, 1.0f));
            const float impulseMagnitude =
                -(1.0f + restitution) * relativeNormalVelocity / normalEffectiveInverseMass;

            if (impulseMagnitude > 0.0f)
            {
                const math::Vec3 impulseOnParticle = contact.Normal * impulseMagnitude;
                probe.Begin();
                particle.Velocity += impulseOnParticle * particleInverseMass;
                body.AddImpulseAtPoint(-impulseOnParticle, impulsePoint);
                probe.End(FluidExchangeKind::Normal, -impulseOnParticle);

                ++statistics.AppliedImpulseCount;
                statistics.TotalNormalImpulse += impulseMagnitude;
            }
        }
    }

    // ------------------------------------------------------------------------
    // SPH pressure reaction
    // ------------------------------------------------------------------------
    if (settings.PressureReactionCoefficient > 0.0f && context.DeltaTime > 0.0f)
    {
        // FluidParticleを半径rの代表面要素として扱い、投影面積 pi*r^2 へ正圧を作用させます。
        // SPHの線形EOSは自由表面付近で負圧を持つ場合がありますが、初版では境界への吸着を
        // 発生させないため正圧だけをRigidBody反作用へ変換します。
        const float positivePressure = std::max(0.0f, particle.Pressure);
        const float projectedArea = detail::FluidKernelPi * settings.ParticleRadius * settings.ParticleRadius;
        const float pressureImpulseMagnitude = positivePressure
            * projectedArea
            * settings.PressureReactionCoefficient
            * context.DeltaTime;

        if (pressureImpulseMagnitude > math::Epsilon)
        {
            const math::Vec3 pressureImpulseOnParticle = contact.Normal * pressureImpulseMagnitude;
            probe.Begin();
            particle.Velocity += pressureImpulseOnParticle * particleInverseMass;
            body.AddImpulseAtPoint(-pressureImpulseOnParticle, impulsePoint);
            probe.End(FluidExchangeKind::Pressure, -pressureImpulseOnParticle);

            ++statistics.AppliedPressureImpulseCount;
            statistics.TotalPressureImpulse += pressureImpulseMagnitude;
        }
    }

    // ------------------------------------------------------------------------
    // Buoyancy impulse
    // ------------------------------------------------------------------------
    if (settings.BuoyancyCoefficient > 0.0f
        && context.DeltaTime > 0.0f
        && displacedFluidFraction > 0.0f)
    {
        // Particle MassをそのParticleが代表するFluid質量とみなし、Colliderが排除した割合だけを
        // displaced fluid massとして数えます。Archimedesの原理 F_b = -m_displaced * g を
        // impulseへ積分するため、流体密度を別の定数として二重管理する必要がありません。
        const float displacedFluidMass = particleMass
            * displacedFluidFraction
            * settings.BuoyancyCoefficient;
        const math::Vec3 buoyancyImpulseOnBody = -body.GetGravity()
            * displacedFluidMass
            * context.DeltaTime;
        const float buoyancyImpulseMagnitude = buoyancyImpulseOnBody.Length();

        if (buoyancyImpulseMagnitude > math::Epsilon)
        {
            // BuoyancyはFluid内部の圧力勾配がBodyへ伝える反作用なので、Bodyだけへ外力を追加せず、
            // Particleへ等量反対向きImpulseを返してCoupling内部の運動量交換として扱います。
            probe.Begin();
            body.AddImpulseAtPoint(buoyancyImpulseOnBody, impulsePoint);
            particle.Velocity -= buoyancyImpulseOnBody * particleInverseMass;
            probe.End(FluidExchangeKind::Buoyancy, buoyancyImpulseOnBody);

            ++statistics.AppliedBuoyancyImpulseCount;
            statistics.TotalBuoyancyImpulse += buoyancyImpulseMagnitude;
            statistics.TotalDisplacedFluidMass += displacedFluidMass;
        }
    }

    // ------------------------------------------------------------------------
    // Tangential drag impulse
    // ------------------------------------------------------------------------
    if (settings.DragCoefficient > 0.0f)
    {
        bodyPointVelocity = body.GetLinearVelocity()
            + math::Vec3::Cross(body.GetAngularVelocity(), leverArm);
        relativeVelocity = particle.Velocity - bodyPointVelocity;
        const math::Vec3 tangentialVelocity = relativeVelocity
            - contact.Normal * math::Vec3::Dot(relativeVelocity, contact.Normal);
        const float tangentialSpeedSq = tangentialVelocity.LengthSq();

        if (tangentialSpeedSq > math::Epsilon * math::Epsilon)
        {
            const float tangentialSpeed = std::sqrt(tangentialSpeedSq);
            const math::Vec3 tangent = tangentialVelocity / tangentialSpeed;
            const float dragEffectiveInverseMass = detail::ComputeDirectionalEffectiveInverseMass(
                particleInverseMass,
                body.GetInverseMass(),
                bodyInverseInertia,
                leverArm,
                tangent);

            if (dragEffectiveInverseMass > math::Epsilon)
            {
                const float dragImpulseMagnitude = settings.DragCoefficient
                    * tangentialSpeed / dragEffectiveInverseMass;
                const math::Vec3 dragImpulseOnParticle = -tangent * dragImpulseMagnitude;

                probe.Begin();
                particle.Velocity += dragImpulseOnParticle * particleInverseMass;
                body.AddImpulseAtPoint(-dragImpulseOnParticle, impulsePoint);
                probe.End(FluidExchangeKind::Drag, -dragImpulseOnParticle);

                ++statistics.AppliedDragImpulseCount;
                statistics.TotalDragImpulse += dragImpulseMagnitude;
            }
        }
    }

    return true;
}

template <typename TBody>
void ResolveFluidParticlesAgainstBody(const FluidRigidBodyKernelContext& context,
    std::span<FluidParticle> particles, TBody& body)
{
    FluidRigidBodyCouplingStatistics& statistics = context.Statistics;
    ++statistics.DynamicBodyCount;
    FluidColliderBroadPhaseBounds broadPhaseBounds{};
    if (ComputeFluidColliderBroadPhaseBounds(
        context.Settings.ParticleRadius,
        body.GetPose(),
        body.GetShape(),
        broadPhaseBounds) == false)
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
        if (ResolveFluidParticleAgainstBody(context, particle, body) == true)
        {
            ++statistics.ResolvedContactCount;
        }
    }
}

} // namespace Raven::ph
