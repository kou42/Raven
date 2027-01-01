#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "Raven/Physics/Collision/Geometry/ContactGeometry.h"
#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/Collision/Geometry/TriangleBVH.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshView.h"

namespace Raven::ph
{

// ワールドへ配置した三角形Meshです。OffsetはPoseの行列を掛ける前のローカル座標へ加えます。
// Meshは借用であり、この値を使う間は元の頂点・Index配列を保持してください。
struct TriangleMeshInstance
{
    TriangleMeshView Mesh{};
    ShapePose Pose{};
    math::Vec3 Offset{};
};

struct TriangleMeshContactStatistics
{
    // 面積のない三角形を除き、最近接計算をした数です。
    uint64_t NarrowPhaseTriangleTestCount = 0u;
    // そのうちCapsuleの半径以内にあった数です。
    uint64_t OverlapTriangleCount = 0u;
};

// ============================================================================
// ワールド空間からのBVH Query
// ============================================================================
// 候補の三角形番号（BVH::GetTriangle()の番号）を返します。outTriangleIndicesは最初に空にします。
// falseはBVHを使えないこと（BVHが空、Scaleの成分が0、入力が無効）を表し、候補が0件の場合はtrueです。
// falseの場合は、下の候補を受け取らない関数（全三角形の走査）を使えば、同じ意味の結果を得られます。

// World RayをMeshのローカル空間へ変換し、BVH候補Triangleを返します。
// 配置が非特異なTRSである限りRay parameter tは変換前後で一致します。
bool QueryTriangleBVHByWorldRay(
    const math::Vec3& worldOrigin,
    const math::Vec3& worldDirection,
    float maxFraction,
    const ShapePose& pose,
    const math::Vec3& offset,
    const TriangleBVH& bvh,
    std::vector<uint32_t>& outTriangleIndices,
    TriangleBVH::QueryStatistics* statistics = nullptr);

// World AABBの8 cornerをMesh Localへ変換し、その点群を包むLocal AABBでBVHをQueryします。
// 回転・非一様Scaleでは保守的Local AABBとなるため、候補増加を許容して取りこぼしを防ぎます。
bool QueryTriangleBVHByWorldAABB(
    const AABB& worldBounds,
    const ShapePose& pose,
    const math::Vec3& offset,
    const TriangleBVH& bvh,
    std::vector<uint32_t>& outTriangleIndices,
    TriangleBVH::QueryStatistics* statistics = nullptr);

// ============================================================================
// 三角形MeshへのRayとCapsule接触
// ============================================================================
// bvhとcandidatesを受け取る版は候補だけを、受け取らない版は全三角形を調べます。
// 同じ貫通量・同じ距離の三角形が複数ある場合は、先に調べた三角形が残るため、
// 両者で選ばれる三角形が異なる場合があります。

// 両面の三角形を対象に最も手前の交点を返します。法線はRayと逆側へ向けます。
bool RayCastTriangleMesh(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TriangleMeshInstance& instance,
    float& outFraction,
    math::Vec3& outNormal);

bool RayCastTriangleMesh(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const TriangleMeshInstance& instance,
    const TriangleBVH& bvh,
    std::span<const uint32_t> candidates,
    float& outFraction,
    math::Vec3& outNormal);

// 最も深い1つの三角形との接触を返します。法線はCapsuleからMeshへ向きます。
// falseの場合、outContactは変更しません。pStatisticsは接触の有無にかかわらず書き込みます。
bool GenerateCapsuleTriangleMeshContact(
    const Capsule& capsule,
    const TriangleMeshInstance& instance,
    ContactGeometry& outContact,
    TriangleMeshContactStatistics* pStatistics = nullptr);

bool GenerateCapsuleTriangleMeshContact(
    const Capsule& capsule,
    const TriangleMeshInstance& instance,
    const TriangleBVH& bvh,
    std::span<const uint32_t> candidates,
    ContactGeometry& outContact,
    TriangleMeshContactStatistics* pStatistics = nullptr);

} // namespace Raven::ph
