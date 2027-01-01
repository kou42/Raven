#include "Raven/Physics/Collision/ColliderGeometry.h"

#include "Raven/Physics/Collision/StaticMeshTriangleBVH.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{

ShapePose MakeShapePose(const TransformComponent& transform)
{
    return ShapePose{ transform.Position, transform.Rotation, transform.Scale };
}

bool TryMakeSphere(
    const TransformComponent& transform,
    const ColliderComponent& collider,
    SphereGeometry& outSphere)
{
    if (collider.Type != ColliderType::Sphere || collider.Radius <= 0.0f)
    {
        return false;
    }

    // Sphereは回転の影響を受けないため、Offsetもワールド軸のまま加えます。
    outSphere.Center = transform.Position + collider.Offset;
    outSphere.Radius = collider.Radius;
    return true;
}

bool TryMakePlane(
    const TransformComponent& transform,
    const ColliderComponent& collider,
    PlaneGeometry& outPlane)
{
    if (collider.Type != ColliderType::Plane)
    {
        return false;
    }
    return TryBuildPlane(
        transform.Position,
        collider.Offset,
        collider.PlaneNormal,
        collider.PlaneOffset,
        outPlane);
}

TriangleMeshInstance MakeTriangleMeshInstance(
    const TransformComponent& transform,
    const ColliderComponent& collider)
{
    return TriangleMeshInstance{
        MakeTriangleMeshView(*collider.StaticMeshGeometry),
        MakeShapePose(transform),
        collider.Offset
    };
}

} // namespace Raven::ph
