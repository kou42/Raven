#pragma once

#include "Raven/Math/MathUtility.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/AABBGeometry.h"
#include "Raven/Physics/Collision/Geometry/CapsuleGeometry.h"
#include "Raven/Physics/Collision/Geometry/OBBGeometry.h"

namespace Raven::ph
{

// ============================================================================
// Scene非依存の形状記述
// ============================================================================
// 接触・Ray・境界の計算は、ワールド空間で確定した形状の値だけを受け取ります。
// Box / CapsuleはOBB / Capsuleを、境界はAABBをそのまま使い、同じ意味の型を増やしません。
// ここにはSphere / Planeの値と、配置（ShapePose）から各形状を組み立てる関数を置きます。

// 形状を置く位置・回転・拡縮です。回転はRadianのEuler角で、行列は T * Rx * Ry * Rz * S です。
// TransformComponentと同じ規約の値だけを持ち、Entityや親子関係は扱いません。
struct ShapePose
{
    math::Vec3 Position{ 0.0f, 0.0f, 0.0f };
    math::Vec3 Rotation{ 0.0f, 0.0f, 0.0f };
    math::Vec3 Scale{ 1.0f, 1.0f, 1.0f };

    math::Mat4 GetTransform() const;
};

// ワールド空間の球です。
struct SphereGeometry
{
    math::Vec3 Center{};
    float Radius = 0.5f;
};

// ワールド空間の無限平面です。Normalは単位ベクトル、Pointは平面上の任意の1点です。
struct PlaneGeometry
{
    math::Vec3 Normal{ 0.0f, 1.0f, 0.0f };
    math::Vec3 Point{};
};

// 以下のTryBuild系は、既存ColliderComponentと同じ規約でワールド形状を組み立てます。
// Scaleは反映しません。寸法は絶対値を使い、0の寸法ではfalseを返してoutを変更しません。
// 非有限値は検査しません。外部入力は組み立てた後にIsValidShape()で確認してください。

// localOffsetは回転後の形状の軸に沿って加えます。
bool TryBuildOBB(
    const ShapePose& pose,
    const math::Vec3& localOffset,
    const math::Vec3& halfExtents,
    OBB& outOBB);

// 中心線分はローカルY軸方向、halfLengthは中心線分の半長です。localOffsetは回転後の軸に沿って加えます。
bool TryBuildCapsule(
    const ShapePose& pose,
    const math::Vec3& localOffset,
    float radius,
    float halfLength,
    Capsule& outCapsule);

// normalは正規化して保持します。長さの2乗が1e-12以下ならfalseを返します。
// worldOffsetは回転させず位置へ加え、planeOffsetは正規化後の法線方向へ加えます。
bool TryBuildPlane(
    const math::Vec3& position,
    const math::Vec3& worldOffset,
    const math::Vec3& normal,
    float planeOffset,
    PlaneGeometry& outPlane);

// 全成分が有限で、寸法が正、軸と法線が単位長（誤差1e-3以内）ならtrueです。
// OBBは軸同士の直交も確認します。接触・Ray関数は毎回の検査を行わないため、外部入力の確認に使います。
bool IsValidShape(const SphereGeometry& sphere);
bool IsValidShape(const PlaneGeometry& plane);
bool IsValidShape(const OBB& box);
bool IsValidShape(const Capsule& capsule);

// 有限形状を包むワールドAABBです。
AABB ComputeBounds(const SphereGeometry& sphere);
AABB ComputeBounds(const OBB& box);
AABB ComputeBounds(const Capsule& capsule);

// ローカル境界の8隅を変換し、その全点を包む保守的なAABBを返します。
// localOffsetは行列を掛ける前のローカル座標へ加えます。
AABB ComputeTransformedBounds(
    const math::Mat4& worldTransform,
    const math::Vec3& localOffset,
    const math::Vec3& localMinimum,
    const math::Vec3& localMaximum);

} // namespace Raven::ph
