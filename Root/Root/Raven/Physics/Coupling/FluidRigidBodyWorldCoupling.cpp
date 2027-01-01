#include "Raven/Physics/Coupling/FluidRigidBodyWorldCoupling.h"

#include <algorithm>
#include <cmath>

#include "Raven/Physics/Coupling/FluidRigidBodyKernel.h"
#include "Raven/Physics/Fluid/FluidCouplingBinding.h"
#include "Raven/Physics/RigidBody/RigidBodyKernel.h"
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

namespace Raven::ph
{
namespace
{
// RigidBodyWorldの1つのDynamic剛体を、流体との応答の計算へ渡します。
// Worldは値の写しだけを返すため、力積を加えるたびに状態を読み直します。姿勢と形状は力積では変わりません。
class WorldFluidBody
{
public:
    WorldFluidBody(RigidBodyWorld& world, RigidBodyId id, const RigidBodyColliderState& collider,
        const ShapePose& pose, const RigidBodyState& state)
        : m_World(world), m_Id(id), m_Collider(collider), m_Pose(pose), m_State(state)
    {
    }

    const ShapePose& GetPose() const { return m_Pose; }
    const RigidBodyShape& GetShape() const { return m_Collider.Shape; }
    float GetRestitution() const { return m_Collider.Material.Restitution; }
    float GetInverseMass() const { return m_State.InverseMass; }
    math::Vec3 GetLinearVelocity() const { return m_State.LinearVelocity; }
    math::Vec3 GetAngularVelocity() const { return m_State.AngularVelocity; }
    math::Vec3 GetCenterOfMass() const
    {
        math::Vec3 center = m_Pose.Position;
        m_World.TryGetCenterOfMass(m_Id, center);
        return center;
    }
    math::Mat3 GetWorldInverseInertia() const
    {
        return ComputeWorldInverseInertia(m_Pose.Rotation, &m_State, &m_Collider.Shape);
    }
    math::Vec3 GetGravity() const { return m_World.EvaluateGravity(GetCenterOfMass()); }

    void AddImpulseAtPoint(const math::Vec3& impulse, const math::Vec3& worldPoint)
    {
        Update(m_World.AddImpulseAtPoint(m_Id, impulse, worldPoint));
    }
    void AddAngularImpulse(const math::Vec3& angularImpulse)
    {
        Update(m_World.AddAngularImpulse(m_Id, angularImpulse));
    }

    RigidBodyImpulseSample BeginSample() const
    {
        RigidBodyImpulseSample sample;
        sample.m_Body = ToExchangeBodyId(m_Id);
        sample.m_HasBody = true;
        sample.m_InverseMass = m_State.InverseMass;
        sample.m_InverseInertia = GetWorldInverseInertia();
        sample.m_Center = GetCenterOfMass();
        sample.m_Before = {m_State.LinearVelocity, m_State.AngularVelocity};
        sample.m_After = sample.m_Before;
        return sample;
    }
    void EndSample(RigidBodyImpulseSample& sample) const
    {
        sample.m_After = {m_State.LinearVelocity, m_State.AngularVelocity};
    }

    bool HasRejectedImpulse() const { return m_HasRejectedImpulse; }

private:
    void Update(bool isApplied)
    {
        // 粒子側は既に変わっているため、剛体が受け取れなかったことを呼び出し側へ必ず伝えます。
        m_HasRejectedImpulse = m_HasRejectedImpulse || isApplied == false;
        m_World.TryGetState(m_Id, m_State);
    }

private:
    RigidBodyWorld& m_World;
    RigidBodyId m_Id;
    const RigidBodyColliderState& m_Collider;
    const ShapePose& m_Pose;
    RigidBodyState m_State;
    bool m_HasRejectedImpulse = false;
};

bool IsFluidShape(const RigidBodyColliderState& collider)
{
    return collider.IsTrigger == false
        && (collider.Shape.Type == ColliderType::Sphere || collider.Shape.Type == ColliderType::Box);
}
}

ExchangeBodyId ToExchangeBodyId(RigidBodyId id)
{
    return {id.Index, id.Generation, id.WorldId};
}

bool HasFiniteFluidParticles(std::span<const FluidParticle> particles)
{
    return std::all_of(particles.begin(), particles.end(), [](const FluidParticle& particle)
    {
        return IsFiniteCenterOfMassVector(particle.Position) && IsFiniteCenterOfMassVector(particle.Velocity)
            && std::isfinite(particle.Pressure) && std::isfinite(particle.Mass);
    });
}

bool FluidRigidBodyWorldCoupling::Resolve(RigidBodyWorld& world, const FluidCouplingBinding& binding,
    float deltaTime, FluidRigidBodyExchangeLog* pExchangeLog)
{
    if (binding.Particles == nullptr)
    {
        return true;
    }
    // 非有限の位置は遠い粒子として除かれてしまい、異常に気付けません。適用の前に確認します。
    if (std::isfinite(deltaTime) == false || HasFiniteFluidParticles(*binding.Particles) == false)
    {
        return false;
    }
    if (binding.Particles->empty() == true)
    {
        return true;
    }

    world.GetBodies(m_Bodies);
    RigidBodyColliderState collider;
    RigidBodyState state;
    ShapePose pose;
    if (binding.StaticColliderCouplingEnabled == true)
    {
        const FluidStaticColliderCouplingSettings settings = ClampFluidCouplingSettings(binding.StaticColliderSettings);
        for (const RigidBodyId id : m_Bodies)
        {
            if (world.TryGetCollider(id, collider) == false || IsFluidShape(collider) == false
                || world.TryGetState(id, state) == false || state.Type != BodyType::Static
                || world.TryGetPose(id, pose) == false)
            {
                continue;
            }
            ResolveFluidParticlesAgainstStaticShape({settings, m_StaticStatistics, pExchangeLog}, *binding.Particles,
                pose, collider.Shape, collider.Material.Restitution, ToExchangeBodyId(id));
        }
    }

    bool isApplied = true;
    if (binding.RigidBodyCouplingEnabled == true)
    {
        const FluidRigidBodyCouplingSettings settings = ClampFluidCouplingSettings(binding.RigidBodySettings);
        for (const RigidBodyId id : m_Bodies)
        {
            if (world.TryGetCollider(id, collider) == false || IsFluidShape(collider) == false
                || world.TryGetState(id, state) == false || state.Type != BodyType::Dynamic
                || state.InverseMass <= 0.0f || world.TryGetPose(id, pose) == false)
            {
                continue;
            }
            WorldFluidBody body(world, id, collider, pose, state);
            ResolveFluidParticlesAgainstBody(
                {settings, m_RigidBodyStatistics, pExchangeLog, std::max(0.0f, deltaTime)}, *binding.Particles, body);
            isApplied = isApplied && body.HasRejectedImpulse() == false;
        }
    }
    // 有限な入力でも、応答の結果が有限値を超える場合があります。
    return isApplied && HasFiniteFluidParticles(*binding.Particles);
}

void FluidRigidBodyWorldCoupling::ResetStatistics()
{
    m_StaticStatistics = {};
    m_RigidBodyStatistics = {};
}

} // namespace Raven::ph
