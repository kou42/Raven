#pragma once

#include "Raven/Physics/Collision/Geometry/ContactGeometry.h"
#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"

namespace Raven::ph
{

// ============================================================================
// 形状同士の接触（Narrow Phaseの幾何計算）
// ============================================================================
// ワールド形状の値だけを受け取り、接触していればContactGeometryを書いてtrueを返します。
// Entity・材質・Trigger・Solver状態は扱いません。既存のGenerate...Manifold()は、Componentから
// 形状を組み立ててここへ委譲し、結果にEntityの組と材質を付けます。
//
// 共通の約束:
//   - 法線は引数の順で第1形状から第2形状へ向く単位ベクトルです。引数を入れ替える専用関数はなく、
//     逆順のペアは呼び出し側が入れ替えて法線とFeatureの対応を読み替えます。
//   - 境界がちょうど接する場合も、貫通量0の接触としてtrueを返します。
//   - 半径が0以下の球・Capsuleは接触なしです。非有限値は検査しません（IsValidShape()を参照）。
//   - falseの場合、GenerateBoxPlaneContact()以外はoutContactを変更しません。

// Sphere-Sphere:
// 中心距離と半径和から接触判定し、1接触点を生成します。中心が一致する場合の法線は+Xです。
bool GenerateSphereSphereContact(
    const SphereGeometry& sphereA,
    const SphereGeometry& sphereB,
    ContactGeometry& outContact);

// Sphere-Plane:
// 平面への符号付き距離から貫通量を求めます。平面の裏側へ抜けた球も接触として扱います。
bool GenerateSpherePlaneContact(
    const SphereGeometry& sphere,
    const PlaneGeometry& plane,
    ContactGeometry& outContact);

// Box-Plane:
// OBBの8頂点を平面へ投影し、平面を越えた頂点を最大4点へまとめます。
// 接触しない場合もoutContactを点なしの値へ書き換えます。
bool GenerateBoxPlaneContact(
    const OBB& box,
    const PlaneGeometry& plane,
    ContactGeometry& outContact);

// Sphere-Box:
// OBBローカルで最近接点を求め、外部/内部の両ケースで法線と貫通量を計算します。
bool GenerateSphereBoxContact(
    const SphereGeometry& sphere,
    const OBB& box,
    ContactGeometry& outContact);

// Sphere-Capsule:
// Sphere中心からCapsule中心線分への最近接点を使い、Sphere-Sphereと同じ形へ還元します。
bool GenerateSphereCapsuleContact(
    const SphereGeometry& sphere,
    const Capsule& capsule,
    ContactGeometry& outContact);

// Capsule-Capsule:
// 2本の中心線分の最近接点を求め、その距離と半径和から接触を生成します。
bool GenerateCapsuleCapsuleContact(
    const Capsule& capsuleA,
    const Capsule& capsuleB,
    ContactGeometry& outContact);

// Capsule-Plane:
// Capsule中心線分のPlane側端点を使い、半径を考慮した接触を生成します。
bool GenerateCapsulePlaneContact(
    const Capsule& capsule,
    const PlaneGeometry& plane,
    ContactGeometry& outContact);

// Capsule-Box:
// Capsule中心線分とOBBの最近接点を求め、Capsule半径との距離で接触判定します。
bool GenerateCapsuleBoxContact(
    const Capsule& capsule,
    const OBB& box,
    ContactGeometry& outContact);

// Box-Box:
// OBB-OBBの15軸SATを使い、最小貫通軸のFeature種別に応じてFace-Faceは
// Reference/Incident Face clipping、Edge-Edgeは辺同士の最近接点から接触点を生成します。
bool GenerateBoxBoxContact(
    const OBB& boxA,
    const OBB& boxB,
    ContactGeometry& outContact);

// ============================================================================
// 形状へのRay
// ============================================================================
// directionは正規化不要です。outFractionは origin + direction * fraction の係数で、
// maxFraction以内の最も手前の交点を返します。始点が球・Capsuleの内部ならfraction = 0です。
// BoxのRayはOBB::RayCast()、境界のRayはAABB::RayCast()を使います。
bool RayCastSphere(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const SphereGeometry& sphere,
    float& outFraction,
    math::Vec3& outNormal);

// 両面を対象にし、法線はRayと逆側へ向けます。
bool RayCastPlane(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const PlaneGeometry& plane,
    float& outFraction,
    math::Vec3& outNormal);

// Ray-Capsule:
// 有限円柱と両端半球を評価し、最短fractionと表面法線を返します。
bool RayCastCapsule(
    const math::Vec3& origin,
    const math::Vec3& direction,
    float maxFraction,
    const Capsule& capsule,
    float& outFraction,
    math::Vec3& outNormal);

} // namespace Raven::ph
