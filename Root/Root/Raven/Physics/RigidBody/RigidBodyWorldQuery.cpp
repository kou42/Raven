#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <cmath>

#include "Raven/Physics/Collision/Geometry/ShapeContact.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshQuery.h"

namespace Raven::ph
{

bool RigidBodyWorld::PassesFilter(const Body& body, const RigidBodyQueryFilter& filter)
{
    if ((body.Filter.Layer & filter.LayerMask) == 0u
        || (body.IsTrigger == true && filter.IncludeTriggers == false)
        || (body.Shape.Type == ColliderType::Plane && filter.IncludePlanes == false))
    {
        return false;
    }
    switch (body.State.Type)
    {
    case BodyType::Static:
        return filter.IncludeStatic;
    case BodyType::Kinematic:
        return filter.IncludeKinematic;
    case BodyType::Dynamic:
        return filter.IncludeDynamic;
    default:
        return false;
    }
}

bool RigidBodyWorld::RayCastBody(
    const Body& body,
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    std::vector<std::uint32_t>& candidates,
    float& outFraction,
    math::Vec3& outNormal) const
{
    const RigidBodyShape& shape = body.Shape;
    switch (shape.Type)
    {
    case ColliderType::Sphere:
        return RayCastSphere(origin, direction, maxFraction,
            SphereGeometry{ body.Pose.Position + shape.Offset, shape.Radius }, outFraction, outNormal);
    case ColliderType::Box:
    {
        OBB box{};
        return TryBuildOBB(body.Pose, shape.Offset, shape.HalfExtents, box)
            && box.RayCast(origin, direction, maxFraction, outFraction, &outNormal);
    }
    case ColliderType::Capsule:
    {
        Capsule capsule{};
        return TryBuildCapsule(body.Pose, shape.Offset, shape.Radius, shape.HalfLength, capsule)
            && RayCastCapsule(origin, direction, maxFraction, capsule, outFraction, outNormal);
    }
    case ColliderType::Plane:
    {
        PlaneGeometry plane{};
        return TryBuildBodyPlane(body, plane)
            && RayCastPlane(origin, direction, maxFraction, plane, outFraction, outNormal);
    }
    case ColliderType::StaticMesh:
    {
        const TriangleMeshInstance instance{ body.pMesh->GetView(), body.Pose, shape.Offset };
        const TriangleBVH& bvh = body.pMesh->GetBVH();
        if (QueryTriangleBVHByWorldRay(origin, direction, maxFraction, body.Pose, shape.Offset, bvh, candidates) == false)
        {
            return RayCastTriangleMesh(origin, direction, maxFraction, instance, outFraction, outNormal);
        }
        return RayCastTriangleMesh(origin, direction, maxFraction, instance, bvh, candidates, outFraction, outNormal);
    }
    default:
        return false;
    }
}

bool RigidBodyWorld::RayCast(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const RigidBodyQueryFilter& filter,
    RigidBodyRayHit& outHit) const
{
    const float lengthSquared = direction.LengthSq();
    if (IsFiniteCenterOfMassVector(origin) == false || std::isfinite(lengthSquared) == false
        || lengthSquared <= 1.0e-12f || std::isfinite(maxFraction) == false || maxFraction < 0.0f)
    {
        return false;
    }

    bool hasHit = false;
    float closest = maxFraction;
    RigidBodyRayHit result{};
    std::vector<std::uint32_t> candidates;
    const auto testBody = [&](std::uint32_t slot)
    {
        // 対象外の剛体で探索範囲を縮めないように、形状を調べる前に除きます。
        const Body& body = m_Bodies[slot];
        float fraction = 0.0f;
        math::Vec3 normal{};
        if (PassesFilter(body, filter) == true
            && RayCastBody(body, origin, direction, closest, candidates, fraction, normal) == true
            && (hasHit == false || fraction < closest))
        {
            hasHit = true;
            closest = fraction;
            result.Body = MakeBodyId(slot);
            result.Fraction = fraction;
            result.Point = origin + direction * fraction;
            result.Normal = normal;
        }
        return closest;
    };

    m_BroadPhase.RayCast(origin, direction, maxFraction, ProxyQueryFilter{},
        [&](ProxyId, std::uint64_t userValue, float, const math::Vec3&, float)
        {
            return testBody(static_cast<std::uint32_t>(userValue));
        });
    for (const std::uint32_t slot : m_Planes)
    {
        testBody(slot);
    }

    if (hasHit == true)
    {
        outHit = result;
    }
    return hasHit;
}

void RigidBodyWorld::QueryAABB(
    const AABB& bounds,
    const RigidBodyQueryFilter& filter,
    std::vector<RigidBodyId>& outBodies) const
{
    outBodies.clear();
    if (bounds.IsValid() == false)
    {
        return;
    }
    m_BroadPhase.QueryAABB(bounds, ProxyQueryFilter{}, [&](ProxyId, std::uint64_t userValue)
        {
            const std::uint32_t slot = static_cast<std::uint32_t>(userValue);
            const Body& body = m_Bodies[slot];
            AABB bodyBounds{};
            // 木の境界は余裕を含むため、形状を包む境界で確かめます。
            if (PassesFilter(body, filter) == true && TryComputeBounds(body, bodyBounds) == true
                && bodyBounds.Overlaps(bounds) == true)
            {
                outBodies.push_back(MakeBodyId(slot));
            }
            return true;
        });
}

} // namespace Raven::ph
