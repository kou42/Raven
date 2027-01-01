#include "Raven/Physics/Collision/AABB.h"
#include "Raven/Physics/Collision/Capsule.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/OBB.h"
#include "Raven/Physics/Collision/StaticMeshTriangleBVH.h"
#include "Raven/Physics/Collision/StaticMeshTriangleBVHQuery.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"

namespace Raven::ph
{
bool ComputeColliderAABB(
    const TransformComponent& transform,
    const ColliderComponent& collider,
    AABB& outAABB)
{
    if (collider.Type == ColliderType::Sphere)
    {
        SphereGeometry sphere{};
        if (TryMakeSphere(transform, collider, sphere) == false)
        {
            return false;
        }

        // Sphereは回転の影響を受けないため従来どおりです。
        // Collider Offsetも既存挙動との互換性を維持します。
        outAABB = ComputeBounds(sphere);
        return true;
    }

    if (collider.Type == ColliderType::Box)
    {
        OBB obb{};
        if (ComputeBoxOBB(transform, collider, obb) == false)
        {
            return false;
        }

        outAABB = ComputeBounds(obb);
        return true;
    }

    if (collider.Type == ColliderType::Capsule)
    {
        Capsule capsule{};
        if (ComputeCapsule(transform, collider, capsule) == false)
        {
            return false;
        }

        outAABB = ComputeBounds(capsule);
        return true;
    }

    if (collider.Type == ColliderType::StaticMesh)
    {
        if (collider.StaticMeshGeometry == nullptr)
        {
            return false;
        }

        math::Vec3 localMinimum{};
        math::Vec3 localMaximum{};
        if (collider.StaticMeshGeometry->GetLocalBounds(localMinimum, localMaximum) == false)
        {
            return false;
        }

        // ====================================================================
        // Static Mesh -> World AABB
        // ====================================================================
        // Terrainは回転・非一様Scaleを含むTransformを持てるため、local AABBのMin/Maxだけを
        // 変換する方法ではworld boundsを正しく包めません。8隅すべてをworldへ変換し、
        // 必ずMesh全体を包含する保守的なAABBを作ります。
        //
        // BroadPhase同期はQueryのたびにも呼ばれるため、全頂点変換は常時負荷になります。
        // Static Geometry側の境界再利用により頂点数に依存しない8点の変換へ抑えます。
        // 回転時は従来のtight boundsより広くなる場合がありますが、実Triangle判定はNarrow Phaseが担当します。
        // Offsetは従来どおりlocal-spaceで加算し、負Scale・非一様Scaleも同じ行列で処理します。
        outAABB = ComputeTransformedBounds(
            transform.GetTransform(),
            collider.Offset,
            localMinimum,
            localMaximum);
        return true;
    }

    // Planeは無限形状なので有限AABBを持ちません。
    return false;
}

bool RayCastStaticMeshCollider(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TransformComponent& transform,
    const ColliderComponent& collider,
    float& outFraction,
    math::Vec3& outNormal)
{
    if (collider.Type != ColliderType::StaticMesh
        || collider.StaticMeshGeometry == nullptr
        || maxFraction < 0.0f
        || direction.LengthSq() <= 1.0e-12f)
    {
        return false;
    }

    const TriangleMeshInstance mesh = MakeTriangleMeshInstance(transform, collider);

    // ========================================================================
    // Triangle BVH candidate query
    // ========================================================================
    // GeometryはLocal SpaceでBVH化し、RayだけをLocalへ逆変換します。
    // Query helperが非特異Transformを扱えない場合やBVH Buildに失敗した場合は、
    // 既存の全Triangle走査へfallbackして正しさを維持します。
    std::shared_ptr<const StaticMeshTriangleBVH> bvh;
    std::vector<uint32_t> candidateTriangles;
    if (mesh.Mesh.GetVertexCount() >= 3u
        && QueryStaticMeshBVHByWorldRay(
            origin,
            direction,
            maxFraction,
            transform,
            collider,
            bvh,
            candidateTriangles) == true)
    {
        return RayCastTriangleMesh(
            origin,
            direction,
            maxFraction,
            mesh,
            *bvh,
            candidateTriangles,
            outFraction,
            outNormal);
    }

    // Indexed / 非Indexed Geometryの両方を全Triangle走査で扱います。
    return RayCastTriangleMesh(origin, direction, maxFraction, mesh, outFraction, outNormal);
}

} // namespace Raven::ph
