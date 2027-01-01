#include "Raven/Physics/Collision/CollisionDetection.h"

#include <cstdint>
#include <memory>
#include <vector>

#include "Raven/Core/CPUProfiler.h"
#include "Raven/Physics/Collision/AABB.h"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/StaticMeshTriangleBVH.h"
#include "Raven/Physics/Collision/StaticMeshTriangleBVHQuery.h"

namespace Raven::ph
{
bool GenerateCapsuleStaticMeshBVHManifold(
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

    // ========================================================================
    // BVH candidate query
    // ========================================================================
    // Capsuleそのものを非一様ScaleのMesh Localへ変換すると楕円断面になり扱いが複雑になります。
    // そこでWorld Capsuleを包むtight AABBを作り、その8 cornerをMesh Localへ戻した保守的AABBで
    // BVHをQueryします。候補は多少増えても、実際に接触し得るTriangleを取りこぼしません。
    std::shared_ptr<const StaticMeshTriangleBVH> bvh;
    std::vector<uint32_t> candidateTriangles;
    const AABB capsuleWorldBounds = ComputeBounds(capsule);
    if (QueryStaticMeshBVHByWorldAABB(
            capsuleWorldBounds,
            staticMeshTransform,
            staticMeshCollider,
            bvh,
            candidateTriangles) == false)
    {
        // Singular Transform / Dynamic Geometry / Build失敗では既存の全Triangle走査へ戻します。
        return GenerateCapsuleStaticMeshManifold(
            capsuleEntity,
            capsuleTransform,
            capsuleCollider,
            staticMeshEntity,
            staticMeshTransform,
            staticMeshCollider,
            outManifold);
    }

    RAVEN_PROFILE_SCOPE("Physics.StaticMesh.CapsuleNarrowPhase");

    ContactGeometry contact{};
    TriangleMeshContactStatistics statistics{};
    const bool hasContact = GenerateCapsuleTriangleMeshContact(
        capsule,
        mesh,
        *bvh,
        candidateTriangles,
        contact,
        &statistics);

    // SourceTriangleCountはBVH構築時に正常Indexだけへ正規化されたTriangle総数です。
    // CandidateTriangleCountとの比をProfiler上で比較することで、実Terrainに対する
    // BVHの枝刈り効果を全走査時の仕事量を基準に定量化できます。
    const uint64_t sourceTriangleCount = static_cast<uint64_t>(bvh->GetTriangleCount());
    const uint64_t candidateTriangleCount = static_cast<uint64_t>(candidateTriangles.size());

    CPUProfiler& profiler = CPUProfiler::Get();
    profiler.AddCounter("Physics.StaticMesh.Capsule.ManifoldCallCount", 1.0);
    profiler.AddCounter(
        "Physics.StaticMesh.Capsule.SourceTriangleCount",
        static_cast<double>(sourceTriangleCount));
    profiler.AddCounter(
        "Physics.StaticMesh.Capsule.CandidateTriangleCount",
        static_cast<double>(candidateTriangleCount));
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
