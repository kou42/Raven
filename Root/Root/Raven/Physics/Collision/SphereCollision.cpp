#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Collision/OBB.h"

namespace Raven::ph
{

bool GenerateSphereSphereManifold(
    Entity sphereEntityA,
    const TransformComponent& sphereTransformA,
    const ColliderComponent& sphereColliderA,
    Entity sphereEntityB,
    const TransformComponent& sphereTransformB,
    const ColliderComponent& sphereColliderB,
    ContactManifold& outManifold)
{
    SphereGeometry sphereA{};
    SphereGeometry sphereB{};
    if (TryMakeSphere(sphereTransformA, sphereColliderA, sphereA) == false
        || TryMakeSphere(sphereTransformB, sphereColliderB, sphereB) == false)
    {
        return false;
    }

    ContactGeometry contact{};
    if (GenerateSphereSphereContact(sphereA, sphereB, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(sphereEntityA, sphereColliderA, sphereEntityB, sphereColliderB, contact);
    return true;
}

bool GenerateSpherePlaneManifold(
    Entity sphereEntity,
    const TransformComponent& sphereTransform,
    const ColliderComponent& sphereCollider,
    Entity planeEntity,
    const TransformComponent& planeTransform,
    const ColliderComponent& planeCollider,
    ContactManifold& outManifold)
{
    SphereGeometry sphere{};
    PlaneGeometry plane{};
    if (TryMakeSphere(sphereTransform, sphereCollider, sphere) == false
        || TryMakePlane(planeTransform, planeCollider, plane) == false)
    {
        return false;
    }

    ContactGeometry contact{};
    if (GenerateSpherePlaneContact(sphere, plane, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(sphereEntity, sphereCollider, planeEntity, planeCollider, contact);
    return true;
}

bool GenerateSphereBoxManifold(
    Entity sphereEntity,
    const TransformComponent& sphereTransform,
    const ColliderComponent& sphereCollider,
    Entity boxEntity,
    const TransformComponent& boxTransform,
    const ColliderComponent& boxCollider,
    ContactManifold& outManifold)
{
    SphereGeometry sphere{};
    OBB box{};
    if (TryMakeSphere(sphereTransform, sphereCollider, sphere) == false
        || ComputeBoxOBB(boxTransform, boxCollider, box) == false)
    {
        return false;
    }

    ContactGeometry contact{};
    if (GenerateSphereBoxContact(sphere, box, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(sphereEntity, sphereCollider, boxEntity, boxCollider, contact);
    return true;
}

} // namespace Raven::ph
