#include "Raven/Physics/Astro/AstroWorld.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
namespace
{
bool CanReceiveGravity(const RigidBodyComponent& rigidBody)
{
    return rigidBody.Type == BodyType::Dynamic && rigidBody.InverseMass > 0.0f;
}

// 番号を再利用したEntityを別の天体と判定できるよう、世代も写します。
AstroBodyId ToAstroBodyId(EntityHandle entity)
{
    return { entity.m_Index, entity.m_Generation };
}

void WakeRigidBody(RigidBodyComponent& rigidBody)
{
    rigidBody.IsSleeping = false;
    rigidBody.SleepTimer = 0.0f;
}
}

void AstroWorld::AccumulateGravityForces(Scene& scene, float fixedDeltaTime)
{
    static_cast<void>(fixedDeltaTime);

    std::vector<AstroBodyState>& bodies = BeginBodyCollection();

    using Clock = std::chrono::steady_clock;
    const auto collectionBegin = Clock::now();

    for (auto [entity, transform, rigidBody, celestialBody]
        : scene.View<TransformComponent, RigidBodyComponent, CelestialBodyComponent>())
    {
        // ShapeCenterは原点位置と重心速度を混ぜる天体状態の収集対象から外す。
        if (rigidBody.GetCenterOfMassMode() != CenterOfMassMode::LegacyOrigin || rigidBody.IsCenterOfMassBlocked()
            || (celestialBody.GenerateGravity == false && celestialBody.ReceiveGravity == false))
        {
            continue;
        }

        AstroBodyState state{};
        state.Id = ToAstroBodyId(entity.GetHandle());
        state.Position = AstroVector3(transform.Position);
        state.Velocity = AstroVector3(rigidBody.LinearVelocity);
        state.Mass = static_cast<double>(rigidBody.Mass);
        state.GenerateGravity = celestialBody.GenerateGravity;
        state.ReceiveGravity = celestialBody.ReceiveGravity;
        bodies.push_back(state);
    }

    const auto collectionEnd = Clock::now();
    GetMutableStatistics().StateCollectionTimeMs =
        std::chrono::duration<double, std::milli>(collectionEnd - collectionBegin).count();

    if (ComputeCollectedGravityForces() == false)
    {
        return;
    }

    const auto feedbackBegin = Clock::now();
    const std::span<const AstroVector3> forces = GetForces();
    for (std::size_t i = 0u; i < bodies.size(); ++i)
    {
        const AstroBodyState& state = bodies[i];
        const EntityHandle entity{ state.Id.Index, state.Id.Generation };
        if (state.ReceiveGravity == false || scene.IsEntityAlive(entity) == false)
        {
            continue;
        }

        RigidBodyComponent* rigidBody =
            scene.TryGetComponent<RigidBodyComponent>(entity.m_Index);
        if (rigidBody == nullptr || CanReceiveGravity(*rigidBody) == false)
        {
            continue;
        }

        const AstroVector3& astroForce = forces[i];
        const math::Vec3 force = astroForce.ToSceneVector();
        if (std::isfinite(force.x) == false
            || std::isfinite(force.y) == false
            || std::isfinite(force.z) == false)
        {
            // double側で有限でもfloat Scene境界への縮小変換でoverflowする可能性があります。
            // 非有限値を既存Rigid Force accumulatorへ流さないことを境界で保証します。
            continue;
        }
        rigidBody->Force += force;
        if (astroForce.LengthSq() > 0.0)
        {
            WakeRigidBody(*rigidBody);
        }
    }
    const auto feedbackEnd = Clock::now();
    GetMutableStatistics().ForceFeedbackTimeMs =
        std::chrono::duration<double, std::milli>(feedbackEnd - feedbackBegin).count();
}

} // namespace Raven::ph
