#include <cmath>
#include <cstdint>

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/CollisionDetection.h"
#include "Raven/Physics/Collision/OBB.h"

namespace Raven::ph
{

bool GenerateSphereCapsuleManifold(
    Entity sphereEntity,
    const TransformComponent& sphereTransform,
    const ColliderComponent& sphereCollider,
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    ContactManifold& outManifold)
{
    Capsule capsule{};
    if (sphereCollider.Type != ColliderType::Sphere
        || ComputeCapsule(capsuleTransform, capsuleCollider, capsule) == false)
    {
        return false;
    }

    // この組み合わせだけは、従来から球の半径の絶対値を使います。
    const SphereGeometry sphere{
        sphereTransform.Position + sphereCollider.Offset,
        std::abs(sphereCollider.Radius)
    };

    ContactGeometry contact{};
    if (GenerateSphereCapsuleContact(sphere, capsule, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(sphereEntity, sphereCollider, capsuleEntity, capsuleCollider, contact);
    return true;
}

bool GenerateCapsuleCapsuleManifold(
    Entity capsuleEntityA,
    const TransformComponent& capsuleTransformA,
    const ColliderComponent& capsuleColliderA,
    Entity capsuleEntityB,
    const TransformComponent& capsuleTransformB,
    const ColliderComponent& capsuleColliderB,
    ContactManifold& outManifold)
{
    Capsule capsuleA{};
    Capsule capsuleB{};
    if (ComputeCapsule(capsuleTransformA, capsuleColliderA, capsuleA) == false
        || ComputeCapsule(capsuleTransformB, capsuleColliderB, capsuleB) == false)
    {
        return false;
    }

    ContactGeometry contact{};
    if (GenerateCapsuleCapsuleContact(capsuleA, capsuleB, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(capsuleEntityA, capsuleColliderA, capsuleEntityB, capsuleColliderB, contact);
    return true;
}

bool GenerateCapsulePlaneManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity planeEntity,
    const TransformComponent& planeTransform,
    const ColliderComponent& planeCollider,
    ContactManifold& outManifold)
{
    Capsule capsule{};
    PlaneGeometry plane{};
    if (ComputeCapsule(capsuleTransform, capsuleCollider, capsule) == false
        || TryMakePlane(planeTransform, planeCollider, plane) == false)
    {
        return false;
    }

    ContactGeometry contact{};
    if (GenerateCapsulePlaneContact(capsule, plane, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(capsuleEntity, capsuleCollider, planeEntity, planeCollider, contact);
    return true;
}

bool GenerateCapsuleBoxManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity boxEntity,
    const TransformComponent& boxTransform,
    const ColliderComponent& boxCollider,
    ContactManifold& outManifold)
{
    Capsule capsule{};
    OBB box{};
    if (ComputeCapsule(capsuleTransform, capsuleCollider, capsule) == false
        || ComputeBoxOBB(boxTransform, boxCollider, box) == false)
    {
        return false;
    }

    return GenerateCapsuleBoxManifold(capsuleEntity, capsule, capsuleCollider,
        boxEntity, box, boxCollider, outManifold);
}

bool GenerateCapsuleBoxManifold(
    Entity capsuleEntity,
    const Capsule& capsule,
    const ColliderComponent& capsuleCollider,
    Entity boxEntity,
    const OBB& box,
    const ColliderComponent& boxCollider,
    ContactManifold& outManifold)
{
    ContactGeometry contact{};
    if (GenerateCapsuleBoxContact(capsule, box, contact) == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(capsuleEntity, capsuleCollider, boxEntity, boxCollider, contact);
    return true;
}

bool GenerateCapsuleStaticMeshManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity staticMeshEntity,
    const TransformComponent& staticMeshTransform,
    const ColliderComponent& staticMeshCollider,
    ContactManifold& outManifold)
{
    if (capsuleCollider.Type != ColliderType::Capsule
        || staticMeshCollider.Type != ColliderType::StaticMesh
        || staticMeshCollider.StaticMeshGeometry == nullptr)
    {
        return false;
    }

    Capsule capsule{};
    if (ComputeCapsule(capsuleTransform, capsuleCollider, capsule) == false)
    {
        return false;
    }

    const TriangleMeshInstance mesh = MakeTriangleMeshInstance(staticMeshTransform, staticMeshCollider);
    if (mesh.Mesh.GetVertexCount() < 3u)
    {
        return false;
    }

    RAVEN_PROFILE_SCOPE("Physics.StaticMesh.CapsuleNarrowPhase");

    ContactGeometry contact{};
    TriangleMeshContactStatistics statistics{};
    const bool hasContact = GenerateCapsuleTriangleMeshContact(capsule, mesh, contact, &statistics);

    // Profiler自体のmutex/文字列処理をTriangle hot loopへ持ち込まないよう、計算側は整数だけを
    // 集計し、Mesh 1回分の判定が終わってからまとめてCounterへ登録します。
    // この経路はBVHを使わないため、CandidateTriangleCountはMesh全Triangle数です。
    CPUProfiler& profiler = CPUProfiler::Get();
    profiler.AddCounter("Physics.StaticMesh.Capsule.ManifoldCallCount", 1.0);
    profiler.AddCounter(
        "Physics.StaticMesh.Capsule.CandidateTriangleCount",
        static_cast<double>(mesh.Mesh.GetTriangleCount()));
    profiler.AddCounter(
        "Physics.StaticMesh.Capsule.NarrowPhaseTriangleTestCount",
        static_cast<double>(statistics.NarrowPhaseTriangleTestCount));
    profiler.AddCounter(
        "Physics.StaticMesh.Capsule.OverlapTriangleCount",
        static_cast<double>(statistics.OverlapTriangleCount));

    if (hasContact == false)
    {
        return false;
    }

    outManifold = BuildContactManifold(
        capsuleEntity,
        capsuleCollider,
        staticMeshEntity,
        staticMeshCollider,
        contact);
    return true;
}

} // namespace Raven::ph
