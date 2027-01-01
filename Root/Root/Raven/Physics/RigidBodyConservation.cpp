#include "Raven/Physics/RigidBodyConservation.h"

#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
RigidBodyObservation ObserveRigidBody(const Scene& scene, Entity entity,
    const conservation::ConservationObservationStamp& stamp, std::uint64_t membershipGeneration,
    conservation::ConservationCollector& collector)
{
    using Error = RigidBodyObservationError;
    if (scene.IsEntityAlive(entity) == false)
    {
        return RejectRigidBodyObservation(Error::MissingEntity, false, stamp, membershipGeneration, collector);
    }
    const auto index = entity.GetIndex();
    const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(index);
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(index);
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(index);
    if (pBody == nullptr || pTransform == nullptr || pCollider == nullptr)
    {
        return RejectRigidBodyObservation(Error::MissingComponents, false, stamp, membershipGeneration, collector);
    }
    const ShapePose pose = MakeShapePose(*pTransform);
    const bool hasHierarchy = scene.GetEntityParent(entity.GetHandle())
        || scene.GetEntityChildren(entity.GetHandle()).empty() == false
        || scene.HasComponent<LocalTransformComponent>(index)
        || scene.HasComponent<AnimatorComponent>(index);
    return ObserveRigidBodyState({index, entity.GetGeneration(), *pBody, pose, *pCollider, pCollider->IsTrigger,
        pBody->GetCenterOfMassMode(), hasHierarchy, pBody->IsCenterOfMassBlocked(),
        scene.GetPhysicsWorld().IsCenterOfMassBodyAvailable(scene, entity, pBody)},
        stamp, membershipGeneration, collector);
}
}
