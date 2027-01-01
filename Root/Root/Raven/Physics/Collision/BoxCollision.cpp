#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Collision/OBB.h"

namespace Raven::ph
{

bool GenerateBoxBoxManifold(
    Entity entityA,
    const TransformComponent& transformA,
    const ColliderComponent& colliderA,
    Entity entityB,
    const TransformComponent& transformB,
    const ColliderComponent& colliderB,
    ContactManifold& outManifold)
{
    OBB boxA{};
    OBB boxB{};
    if (ComputeBoxOBB(transformA, colliderA, boxA) == false
        || ComputeBoxOBB(transformB, colliderB, boxB) == false)
    {
        return false;
    }

    ContactGeometry contact{};
    if (GenerateBoxBoxContact(boxA, boxB, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(entityA, colliderA, entityB, colliderB, contact);
    return true;
}

} // namespace Raven::ph
