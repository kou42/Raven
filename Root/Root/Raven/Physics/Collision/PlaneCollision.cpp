#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Collision/OBB.h"

namespace Raven::ph
{

bool GenerateBoxPlaneManifold(
    Entity boxEntity,
    const TransformComponent& boxTransform,
    const ColliderComponent& boxCollider,
    Entity planeEntity,
    const TransformComponent& planeTransform,
    const ColliderComponent& planeCollider,
    ContactManifold& outManifold)
{
    OBB box{};
    PlaneGeometry plane{};
    if (TryMakePlane(planeTransform, planeCollider, plane) == false
        || ComputeBoxOBB(boxTransform, boxCollider, box) == false)
    {
        return false;
    }

    // 従来と同じく、頂点が平面を越えていない場合も点なしのManifoldを書き込みます。
    ContactGeometry contact{};
    const bool hasContact = GenerateBoxPlaneContact(box, plane, contact);
    outManifold = BuildContactManifold(boxEntity, boxCollider, planeEntity, planeCollider, contact);
    return hasContact;
}

} // namespace Raven::ph
