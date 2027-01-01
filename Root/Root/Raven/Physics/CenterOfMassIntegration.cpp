#include "Raven/Physics/CenterOfMassIntegration.h"

#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Core/CPUProfiler.h"
#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <typeinfo>

namespace Raven::ph
{
math::Vec3 ResolveShapeCenterOffset(
    const RigidBodyComponent& body, const TransformComponent& transform, const ColliderComponent& collider)
{
    return ResolveShapeCenterOffset(body, transform.Rotation, collider);
}
namespace
{
bool HasSupportedConfiguration(const Scene& scene, Entity entity, const RigidBodyComponent& body,
    const TransformComponent& transform, const ColliderComponent& collider)
{
    if (body.Type != BodyType::Dynamic || collider.IsTrigger || scene.GetEntityParent(entity.GetHandle())
        || scene.HasComponent<LocalTransformComponent>(entity.GetIndex())
        || scene.HasComponent<AnimatorComponent>(entity.GetIndex())
        || scene.HasComponent<CelestialBodyComponent>(entity.GetIndex())
        || scene.HasComponent<ElectricChargeComponent>(entity.GetIndex())
        || std::isfinite(body.Mass) == false || body.Mass <= 0.0f
        || std::isfinite(body.InverseMass) == false || body.InverseMass <= 0.0f
        || std::abs(static_cast<double>(body.Mass) * body.InverseMass - 1.0) > 1.0e-6
        || IsFiniteCenterOfMassVector(transform.Position) == false
        || IsFiniteCenterOfMassVector(transform.Rotation) == false
        || IsFiniteCenterOfMassVector(transform.Scale) == false
        || IsFiniteCenterOfMassVector(body.LinearVelocity) == false
        || IsFiniteCenterOfMassVector(body.AngularVelocity) == false
        || IsFiniteCenterOfMassVector(body.Force) == false
        || IsFiniteCenterOfMassVector(body.Torque) == false
        || std::isfinite(body.LinearDamping) == false || std::isfinite(body.AngularDamping) == false
        || IsFiniteCenterOfMassVector(collider.Offset) == false)
    {
        return false;
    }
    if (body.OrientationInitialized)
    {
        const float length = body.Orientation.LengthSq();
        if (std::isfinite(length) == false || length <= 1.0e-12f)
        {
            return false;
        }
    }
    if (collider.Type == ColliderType::Box)
    {
        if (IsFiniteCenterOfMassVector(collider.HalfExtents) == false || collider.HalfExtents.x <= 0.0f
            || collider.HalfExtents.y <= 0.0f || collider.HalfExtents.z <= 0.0f)
        {
            return false;
        }
    }
    else if (collider.Type == ColliderType::Sphere || collider.Type == ColliderType::Capsule)
    {
        if (std::isfinite(collider.Radius) == false || collider.Radius <= 0.0f
            || (collider.Type == ColliderType::Capsule
                && (std::isfinite(collider.HalfLength) == false || collider.HalfLength < 0.0f)))
        {
            return false;
        }
    }
    else
    {
        return false;
    }
    const auto inertia = ComputeLocalInverseInertia(&body, &collider);
    return inertia[0][0] > 0.0f && inertia[1][1] > 0.0f && inertia[2][2] > 0.0f
        && IsFiniteCenterOfMassVector({ inertia[0][0], inertia[1][1], inertia[2][2] })
        && IsFiniteCenterOfMassVector(transform.Position + ResolveShapeCenterOffset(body, transform, collider));
}
}

Entity PhysicsWorld::CreateCenterOfMassBody(Scene& scene, const TransformComponent& transform,
    const RigidBodyComponent& body, const ColliderComponent& collider)
{
    // SceneGame等の直接制御入口からの持ち込みを許さず、このWorldが生成したEntityだけを登録する。
    if (m_IsStepping || &scene.GetPhysicsWorld() != this || typeid(scene) != typeid(Scene))
    {
        return {};
    }

    Entity entity = scene.CreateEntity("Center of Mass Body");
    entity.GetComponent<TransformComponent>() = transform;
    entity.AddComponent<RigidBodyComponent>(body);
    entity.AddComponent<ColliderComponent>(collider);
    if (HasSupportedConfiguration(scene, entity, entity.GetComponent<RigidBodyComponent>(), transform, collider) == false)
    {
        scene.DestroyEntity(entity);
        return {};
    }
    m_CenterOfMassBodies.push_back({ entity.GetHandle() });
    return entity;
}

CenterOfMassChangeResult PhysicsWorld::SetCenterOfMassMode(Scene& scene, Entity entity, CenterOfMassMode mode)
{
    if (m_IsStepping)
    {
        return CenterOfMassChangeResult::DuringStep;
    }
    if (&scene.GetPhysicsWorld() != this || scene.IsEntityAlive(entity) == false)
    {
        return CenterOfMassChangeResult::NotManaged;
    }
    const auto entry = std::find_if(m_CenterOfMassBodies.begin(), m_CenterOfMassBodies.end(),
        [entity](const auto& record) { return record.m_Entity == entity.GetHandle(); });
    if (entry == m_CenterOfMassBodies.end())
    {
        return CenterOfMassChangeResult::NotManaged;
    }

    auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
    if (pBody == nullptr || pTransform == nullptr || pCollider == nullptr
        || (mode != CenterOfMassMode::LegacyOrigin && mode != CenterOfMassMode::ShapeCenter)
        || (entry->m_IsActive
            && IsCenterOfMassBodyAvailable(scene, entity, pBody) == false)
        || HasSupportedConfiguration(scene, entity, *pBody, *pTransform, *pCollider) == false)
    {
        return CenterOfMassChangeResult::InvalidConfiguration;
    }
    if (pBody->GetCenterOfMassMode() == mode)
    {
        return CenterOfMassChangeResult::Applied;
    }
    if (pBody->Force != math::Vec3{} || pBody->Torque != math::Vec3{})
    {
        return CenterOfMassChangeResult::PendingForces;
    }
    if (pCollider->Type != ColliderType::Sphere)
    {
        const math::Vec3 delta = math::Vec3::Cross(pBody->AngularVelocity,
            ResolveShapeCenterOffset(*pBody, *pTransform, *pCollider));
        const math::Vec3 velocity = mode == CenterOfMassMode::ShapeCenter
            ? pBody->LinearVelocity + delta : pBody->LinearVelocity - delta;
        if (IsFiniteCenterOfMassVector(velocity) == false)
        {
            return CenterOfMassChangeResult::InvalidConfiguration;
        }
        pBody->LinearVelocity = velocity;
    }

    entry->m_IsActive = mode == CenterOfMassMode::ShapeCenter;
    entry->m_Collider = *pCollider;
    entry->m_Mass = pBody->Mass;
    entry->m_InverseMass = pBody->InverseMass;
    pBody->m_CenterOfMass.m_Mode = mode;
    pBody->m_CenterOfMass.m_pScene = entry->m_IsActive ? &scene : nullptr;
    pBody->m_CenterOfMass.m_Entity = entry->m_IsActive ? entity.GetHandle() : EntityHandle{};
    pBody->m_CenterOfMass.m_IsBlocked = false;
    pBody->IsSleeping = false;
    pBody->SleepTimer = 0.0f;
    InvalidateCenterOfMassContacts(scene, entity);
    return CenterOfMassChangeResult::Applied;
}

bool PhysicsWorld::IsCenterOfMassBodyAvailable(const Scene& scene, Entity entity, const RigidBodyComponent* pBody) const
{
    const auto entry = std::find_if(m_CenterOfMassBodies.begin(), m_CenterOfMassBodies.end(),
        [entity](const auto& record) { return record.m_Entity == entity.GetHandle(); });
    if (entry == m_CenterOfMassBodies.end() || entry->m_IsActive == false)
    {
        return pBody == nullptr || pBody->GetCenterOfMassMode() == CenterOfMassMode::LegacyOrigin;
    }
    if (pBody == nullptr || pBody->GetCenterOfMassMode() != CenterOfMassMode::ShapeCenter || entity.GetScene() != &scene
        || pBody->m_CenterOfMass.m_pScene != &scene || pBody->m_CenterOfMass.m_Entity != entity.GetHandle()
        || pBody->m_CenterOfMass.m_WasOverwritten)
    {
        return false;
    }
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(entity.GetIndex());
    if (pTransform == nullptr || pCollider == nullptr || pBody->Mass != entry->m_Mass
        || pBody->InverseMass != entry->m_InverseMass || pCollider->Type != entry->m_Collider.Type
        || pCollider->Offset != entry->m_Collider.Offset)
    {
        return false;
    }
    if ((pCollider->Type == ColliderType::Box && pCollider->HalfExtents != entry->m_Collider.HalfExtents)
        || (pCollider->Type != ColliderType::Box && pCollider->Radius != entry->m_Collider.Radius)
        || (pCollider->Type == ColliderType::Capsule && pCollider->HalfLength != entry->m_Collider.HalfLength))
    {
        return false;
    }
    return HasSupportedConfiguration(scene, entity, *pBody, *pTransform, *pCollider);
}

void PhysicsWorld::InvalidateCenterOfMassContacts(Scene& scene, Entity entity)
{
    const auto contains = [entity](const ContactManifold& manifold)
    {
        return manifold.A == entity || manifold.B == entity;
    };
    // 接触を消すと次のStepで支えの変化を検出できないため、触れていた剛体をここで起こします。
    for (const ContactManifold& manifold : m_Manifolds)
    {
        const Entity other = manifold.A == entity ? manifold.B : manifold.A;
        auto* pOther = manifold.IsTrigger == false && contains(manifold) && scene.IsEntityAlive(other)
            ? scene.TryGetComponent<RigidBodyComponent>(other.GetIndex()) : nullptr;
        if (pOther != nullptr && pOther->Type == BodyType::Dynamic)
        {
            WakeRigidBody(*pOther);
        }
    }
    std::erase_if(m_Manifolds, contains);
    std::erase_if(m_PreviousManifolds, contains);
}

void PhysicsWorld::ValidateCenterOfMassBodies(Scene& scene)
{
    std::erase_if(m_CenterOfMassBodies, [&scene](const auto& entry)
    {
        return scene.IsEntityAlive(entry.m_Entity) == false;
    });
    for (const auto& entry : m_CenterOfMassBodies)
    {
        if (entry.m_IsActive == false)
        {
            continue;
        }
        Entity entity(entry.m_Entity, &scene);
        auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
        if (pBody == nullptr || IsCenterOfMassBodyAvailable(scene, entity, pBody) == false)
        {
            if (pBody != nullptr)
            {
                pBody->m_CenterOfMass.m_IsBlocked = true;
            }
            InvalidateCenterOfMassContacts(scene, entity);
            CPUProfiler::Get().AddCounter("Physics.CenterOfMass.InvalidBody", 1.0);
        }
        else
        {
            pBody->m_CenterOfMass.m_IsBlocked = false;
        }
    }
}
}
