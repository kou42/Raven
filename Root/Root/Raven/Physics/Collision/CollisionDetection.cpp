#include "Raven/Physics/Collision/CollisionDetection.h"

#include <algorithm>
#include <cmath>

namespace Raven::ph
{

ContactManifold BuildContactManifold(
    Entity entityA,
    const ColliderComponent& colliderA,
    Entity entityB,
    const ColliderComponent& colliderB,
    const ContactGeometry& geometry)
{
    ContactManifold manifold = MakeContactManifold(entityA, entityB, geometry);
    manifold.Restitution = std::min(
        std::max(colliderA.Restitution, 0.0f),
        std::max(colliderB.Restitution, 0.0f));
    manifold.StaticFriction = std::sqrt(
        std::max(colliderA.StaticFriction, 0.0f)
        * std::max(colliderB.StaticFriction, 0.0f));
    manifold.DynamicFriction = std::sqrt(
        std::max(colliderA.DynamicFriction, 0.0f)
        * std::max(colliderB.DynamicFriction, 0.0f));
    manifold.IsTrigger = colliderA.IsTrigger || colliderB.IsTrigger;
    return manifold;
}

} // namespace Raven::ph
