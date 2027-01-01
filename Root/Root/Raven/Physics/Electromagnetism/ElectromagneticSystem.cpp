#include "Raven/Physics/Electromagnetism/ElectromagneticSystem.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <vector>

#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
namespace
{
bool CanReceiveForce(const RigidBodyComponent& rigidBody)
{
    return rigidBody.GetCenterOfMassMode() == CenterOfMassMode::LegacyOrigin
        && rigidBody.IsCenterOfMassBlocked() == false
        && rigidBody.Type == BodyType::Dynamic
        && rigidBody.InverseMass > 0.0f;
}

bool HasCharge(const ElectricChargeComponent& electricCharge)
{
    return electricCharge.IsEnabled == true && electricCharge.ChargeCoulombs != 0.0;
}

ChargedBodyState GetChargedBodyState(const TransformComponent& transform, const RigidBodyComponent& rigidBody,
    const ElectricChargeComponent& electricCharge)
{
    return { transform.Position, rigidBody.LinearVelocity, electricCharge.ChargeCoulombs, rigidBody.InverseMass };
}

void WakeRigidBody(RigidBodyComponent& rigidBody)
{
    rigidBody.IsSleeping = false;
    rigidBody.SleepTimer = 0.0f;
}

void AddForce(RigidBodyComponent& rigidBody, const math::Vec3& force)
{
    rigidBody.Force += force;
    if (force.LengthSq() > 0.0f)
    {
        WakeRigidBody(rigidBody);
    }
}
}

void ElectromagneticSystem::ApplyElectricFieldForces(Scene& scene) const
{
    if (GetRegisteredElectricFieldCount() == 0u)
    {
        return;
    }

    for (auto [entity, transform, rigidBody, collider, electricCharge]
        : scene.View<TransformComponent, RigidBodyComponent, ColliderComponent, ElectricChargeComponent>())
    {
        static_cast<void>(entity);
        static_cast<void>(collider);

        if (HasCharge(electricCharge) == false || CanReceiveForce(rigidBody) == false)
        {
            continue;
        }
        AddForce(rigidBody, ComputeElectricFieldForce(GetChargedBodyState(transform, rigidBody, electricCharge)));
    }
}

void ElectromagneticSystem::ApplyMagneticFieldForces(Scene& scene) const
{
    if (GetRegisteredMagneticFieldCount() == 0u)
    {
        return;
    }

    for (auto [entity, transform, rigidBody, collider, electricCharge]
        : scene.View<TransformComponent, RigidBodyComponent, ColliderComponent, ElectricChargeComponent>())
    {
        static_cast<void>(entity);
        static_cast<void>(collider);

        if (HasCharge(electricCharge) == false || CanReceiveForce(rigidBody) == false)
        {
            continue;
        }
        // Field評価には現在位置、外積にはfixed-step開始時点のLinearVelocityを使用します。
        AddForce(rigidBody, ComputeMagneticFieldForce(GetChargedBodyState(transform, rigidBody, electricCharge)));
    }
}

void ElectromagneticSystem::ApplyBorisMagneticForces(
    Scene& scene, const math::Vec3& gravity, float fixedDeltaTime) const
{
    if (GetRegisteredMagneticFieldCount() == 0u || std::isfinite(fixedDeltaTime) == false || fixedDeltaTime <= 0.0f)
    {
        return;
    }

    for (auto [entity, transform, rigidBody, collider, electricCharge]
        : scene.View<TransformComponent, RigidBodyComponent, ColliderComponent, ElectricChargeComponent>())
    {
        static_cast<void>(entity);
        static_cast<void>(collider);

        if (HasCharge(electricCharge) == false || CanReceiveForce(rigidBody) == false)
        {
            continue;
        }

        math::Vec3 acceleration = rigidBody.Force * rigidBody.InverseMass;
        // 休眠中の剛体には積分時に重力が加わらないため、ここでも含めません。
        if (rigidBody.UseGravity == true && rigidBody.IsSleeping == false)
        {
            acceleration += gravity;
        }

        const ChargedBodyState state = GetChargedBodyState(transform, rigidBody, electricCharge);
        const math::Vec3 magneticField = EvaluateMagneticField(state.Position);
        math::Vec3 force{};
        if (TryComputeBorisForce(state, magneticField, acceleration, fixedDeltaTime, force) == false)
        {
            continue;
        }
        rigidBody.Force += force;

        // 静止した剛体を重力分の回転だけで起こし続けないよう、起こす条件は従来の磁気力とそろえます。
        if (ComputeMagneticForce(state.ChargeCoulombs, state.Velocity, magneticField).LengthSq() > 0.0f)
        {
            WakeRigidBody(rigidBody);
        }
    }
}

void ElectromagneticSystem::ApplyCoulombForces(Scene& scene)
{
    std::vector<ChargedBodyState> bodies;
    std::vector<RigidBodyComponent*> rigidBodies;

    using Clock = std::chrono::steady_clock;
    const auto collectionBegin = Clock::now();
    for (auto [entity, transform, rigidBody, collider, electricCharge]
        : scene.View<TransformComponent, RigidBodyComponent, ColliderComponent, ElectricChargeComponent>())
    {
        static_cast<void>(entity);
        static_cast<void>(collider);

        // 力を受けない剛体も、他の物体へ力を与える電荷としては数えます。
        if (rigidBody.GetCenterOfMassMode() != CenterOfMassMode::LegacyOrigin || rigidBody.IsCenterOfMassBlocked()
            || HasCharge(electricCharge) == false)
        {
            continue;
        }
        bodies.push_back(GetChargedBodyState(transform, rigidBody, electricCharge));
        rigidBodies.push_back(&rigidBody);
    }
    const auto collectionEnd = Clock::now();

    std::vector<math::Vec3> forces;
    ComputeCollectedCoulombForces(bodies, forces);
    GetMutableStatistics().CoulombStateCollectionTimeMs =
        std::chrono::duration<double, std::milli>(collectionEnd - collectionBegin).count();

    const auto feedbackBegin = Clock::now();
    for (std::size_t i = 0u; i < bodies.size(); ++i)
    {
        const math::Vec3& force = forces[i];
        if (CanReceiveForce(*rigidBodies[i]) == false || std::isfinite(force.x) == false
            || std::isfinite(force.y) == false || std::isfinite(force.z) == false)
        {
            continue;
        }
        AddForce(*rigidBodies[i], force);
    }
    const auto feedbackEnd = Clock::now();
    GetMutableStatistics().CoulombForceFeedbackTimeMs =
        std::chrono::duration<double, std::milli>(feedbackEnd - feedbackBegin).count();
}

} // namespace Raven::ph
