#pragma once

#include "Raven/Physics/Collision/Geometry/ShapeContact.h"
#include "Raven/Physics/Contact.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{

// 幾何計算はGeometry/ShapeContact.hとGeometry/TriangleMeshQuery.hにあります。
// ここの関数は、Componentから形状を組み立てて委譲し、結果へEntityの組と材質を付けます。

// 形状だけの接触結果を、Entityの組・合成した材質・Triggerを持つManifoldへ変換します。
// 物理マテリアル合成則:
// - Restitutionは過大反発を避けるため小さい方を採用
// - 摩擦係数は幾何平均で滑り量の極端な偏りを抑制
// - Triggerはどちらか片方でも有効なら非拘束接触として扱う
ContactManifold BuildContactManifold(
    Entity entityA,
    const ColliderComponent& colliderA,
    Entity entityB,
    const ColliderComponent& colliderB,
    const ContactGeometry& geometry);

// Sphere-Sphere:
// 中心距離と半径和から接触判定し、1接触点マニホールドを生成します。
bool GenerateSphereSphereManifold(
    Entity sphereEntityA,
    const TransformComponent& sphereTransformA,
    const ColliderComponent& sphereColliderA,
    Entity sphereEntityB,
    const TransformComponent& sphereTransformB,
    const ColliderComponent& sphereColliderB,
    ContactManifold& outManifold);

// Sphere-Plane:
// 平面への符号付き距離から貫通量を求め、法線方向をA->B規約へ合わせます。
bool GenerateSpherePlaneManifold(
    Entity sphereEntity,
    const TransformComponent& sphereTransform,
    const ColliderComponent& sphereCollider,
    Entity planeEntity,
    const TransformComponent& planeTransform,
    const ColliderComponent& planeCollider,
    ContactManifold& outManifold);

// Box-Plane:
// OBBの8頂点を平面へ投影し、平面を越えた頂点を最大4点のContact Manifoldへまとめます。
// Boxが回転していてもComputeBoxOBB()のワールド頂点を使うため、面・辺・頂点接触を
// 同じ処理で扱えます。法線は既存Manifold規約に合わせて A(Box) -> B(Plane) 方向です。
bool GenerateBoxPlaneManifold(
    Entity boxEntity,
    const TransformComponent& boxTransform,
    const ColliderComponent& boxCollider,
    Entity planeEntity,
    const TransformComponent& planeTransform,
    const ColliderComponent& planeCollider,
    ContactManifold& outManifold);

// Sphere-Box:
// OBBローカルで最近接点を求め、外部/内部の両ケースで法線と貫通量を計算します。
bool GenerateSphereBoxManifold(
    Entity sphereEntity,
    const TransformComponent& sphereTransform,
    const ColliderComponent& sphereCollider,
    Entity boxEntity,
    const TransformComponent& boxTransform,
    const ColliderComponent& boxCollider,
    ContactManifold& outManifold);

// Sphere-Capsule:
// Sphere中心からCapsule中心線分への最近接点を使い、Sphere-Sphereと同じ形へ還元します。
bool GenerateSphereCapsuleManifold(
    Entity sphereEntity,
    const TransformComponent& sphereTransform,
    const ColliderComponent& sphereCollider,
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    ContactManifold& outManifold);

// Capsule-Capsule:
// 2本の中心線分の最近接点を求め、その距離と半径和から接触を生成します。
bool GenerateCapsuleCapsuleManifold(
    Entity capsuleEntityA,
    const TransformComponent& capsuleTransformA,
    const ColliderComponent& capsuleColliderA,
    Entity capsuleEntityB,
    const TransformComponent& capsuleTransformB,
    const ColliderComponent& capsuleColliderB,
    ContactManifold& outManifold);

// Capsule-Plane:
// Capsule中心線分のPlane側端点を使い、半径を考慮した接触を生成します。
bool GenerateCapsulePlaneManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity planeEntity,
    const TransformComponent& planeTransform,
    const ColliderComponent& planeCollider,
    ContactManifold& outManifold);

// Capsule-Box:
// Capsule中心線分とOBBの最近接点を求め、Capsule半径との距離で接触判定します。
// 計算済み形状を使う経路。接触の規約はTransform版と共通。
bool GenerateCapsuleBoxManifold(
    Entity capsuleEntity,
    const Capsule& capsule,
    const ColliderComponent& capsuleCollider,
    Entity boxEntity,
    const OBB& box,
    const ColliderComponent& boxCollider,
    ContactManifold& outManifold);

bool GenerateCapsuleBoxManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity boxEntity,
    const TransformComponent& boxTransform,
    const ColliderComponent& boxCollider,
    ContactManifold& outManifold);

// Capsule-StaticMesh:
// 全Triangle走査版です。BVHを利用できない場合のfallbackと回帰比較用として維持します。
bool GenerateCapsuleStaticMeshManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity staticMeshEntity,
    const TransformComponent& staticMeshTransform,
    const ColliderComponent& staticMeshCollider,
    ContactManifold& outManifold);

// Capsule-StaticMesh BVH:
// Capsule World AABBからStaticMeshローカルBVH候補を絞り、候補Triangleだけに既存の
// Segment-Triangle最近接Narrow Phaseを適用します。PhysicsWorldのRigidBody接触と
// Character CapsuleCastの双方で利用し、BVH利用不能時は全走査版へfallbackします。
bool GenerateCapsuleStaticMeshBVHManifold(
    Entity capsuleEntity,
    const TransformComponent& capsuleTransform,
    const ColliderComponent& capsuleCollider,
    Entity staticMeshEntity,
    const TransformComponent& staticMeshTransform,
    const ColliderComponent& staticMeshCollider,
    ContactManifold& outManifold);

// ============================================================================
// GenerateBoxBoxManifold
// ============================================================================
// Box ColliderはTransform::Rotationを反映したOBBとして判定します。
// Narrow PhaseではOBB-OBBの15軸SATを使い、最小貫通軸のFeature種別に応じて
// Face-FaceはReference/Incident Face clipping、Edge-Edgeは辺同士の最近接点から
// Contact Manifoldを生成します。
//
// API自体はAABB時代から維持しているため、PhysicsWorld側のdispatchは変更不要です。
bool GenerateBoxBoxManifold(
    Entity boxEntityA,
    const TransformComponent& boxTransformA,
    const ColliderComponent& boxColliderA,
    Entity boxEntityB,
    const TransformComponent& boxTransformB,
    const ColliderComponent& boxColliderB,
    ContactManifold& outManifold);

} // namespace Raven::ph