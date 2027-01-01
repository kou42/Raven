#include "Raven/Physics/Collision/StaticMeshTriangleBVHQuery.h"

#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{
namespace
{
bool ResolveStaticMeshBVH(
    const ColliderComponent& collider,
    std::shared_ptr<const StaticMeshTriangleBVH>& outBVH)
{
    if (collider.Type != ColliderType::StaticMesh || collider.StaticMeshGeometry == nullptr)
    {
        return false;
    }
    outBVH = StaticMeshTriangleBVH::GetOrBuildCached(collider.StaticMeshGeometry);
    return outBVH != nullptr && outBVH->IsEmpty() == false;
}
} // namespace

bool QueryStaticMeshBVHByWorldRay(
    const math::Vec3& worldOrigin,
    const math::Vec3& worldDirection,
    float maxFraction,
    const TransformComponent& staticMeshTransform,
    const ColliderComponent& staticMeshCollider,
    std::shared_ptr<const StaticMeshTriangleBVH>& outBVH,
    std::vector<uint32_t>& outTriangleIndices,
    StaticMeshTriangleBVH::QueryStatistics* statistics)
{
    outBVH.reset();
    outTriangleIndices.clear();
    if (statistics != nullptr)
    {
        statistics->Clear();
    }

    if (maxFraction < 0.0f
        || worldDirection.LengthSq() <= 1.0e-12f
        || ResolveStaticMeshBVH(staticMeshCollider, outBVH) == false)
    {
        return false;
    }

    if (QueryTriangleBVHByWorldRay(
            worldOrigin,
            worldDirection,
            maxFraction,
            MakeShapePose(staticMeshTransform),
            staticMeshCollider.Offset,
            *outBVH,
            outTriangleIndices,
            statistics) == false)
    {
        // 0のScaleなどでローカル空間へ戻せない場合は、BVHを使えないことを呼び出し側へ伝えます。
        outBVH.reset();
        return false;
    }
    return true;
}

bool QueryStaticMeshBVHByWorldAABB(
    const AABB& worldBounds,
    const TransformComponent& staticMeshTransform,
    const ColliderComponent& staticMeshCollider,
    std::shared_ptr<const StaticMeshTriangleBVH>& outBVH,
    std::vector<uint32_t>& outTriangleIndices,
    StaticMeshTriangleBVH::QueryStatistics* statistics)
{
    outBVH.reset();
    outTriangleIndices.clear();
    if (statistics != nullptr)
    {
        statistics->Clear();
    }

    if (worldBounds.IsValid() == false || ResolveStaticMeshBVH(staticMeshCollider, outBVH) == false)
    {
        return false;
    }

    if (QueryTriangleBVHByWorldAABB(
            worldBounds,
            MakeShapePose(staticMeshTransform),
            staticMeshCollider.Offset,
            *outBVH,
            outTriangleIndices,
            statistics) == false)
    {
        // 0のScaleなどでローカル空間へ戻せない場合は、BVHを使えないことを呼び出し側へ伝えます。
        outBVH.reset();
        return false;
    }
    return true;
}

} // namespace Raven::ph
