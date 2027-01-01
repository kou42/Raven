#pragma once

#include "Raven/Math/MathVector.h"

namespace Raven
{

enum class ColliderType
{
    // 既存のSphere / Box / Plane / Capsuleの数値は保存データやEditor連携との互換性のため維持します。
    // 新しいColliderは必ず末尾へ追加し、既存enum値をずらさないようにします。
    Sphere,
    Box,
    Plane,
    Capsule,
    StaticMesh
};

namespace ph
{

// ============================================================================
// RigidBodyShape
// ============================================================================
// 慣性、重心、有限形状の組み立てに使う寸法です。平面の向き、Mesh、材質、Triggerは含みません。
// SceneのColliderComponentと独立したRigidBodyWorldが共通で使います。
struct RigidBodyShape
{
    ColliderType Type = ColliderType::Box;

    // Collider中心をTransform::PositionからずらすOffsetです。
    // Box / Capsule / StaticMeshではShape local-spaceとしてTransformの回転に追従します。
    // Sphereは既存PhysicsWorldの互換契約としてworld軸方向へ直接加算します。Sphere自体は回転に
    // 依存しませんが、中心Offsetまでlocal-space化すると既存Sceneの衝突位置が変わるため、
    // Rigid/Soft Couplingを含む全Sphere経路で Position + Offset の契約を維持します。
    math::Vec3 Offset{ 0.0f, 0.0f, 0.0f };

    // Box用パラメータです。現在はTransform::Rotationを反映したOBBの半サイズです。
    // 既存Scene互換性のためTransform::Scaleとは分離しています。
    math::Vec3 HalfExtents{ 0.5f, 0.5f, 0.5f };

    // Sphere / Capsuleの半径です。
    float Radius = 0.5f;

    // Capsule中心線分の半長です。
    // CapsuleはローカルY軸方向へ -HalfLength ～ +HalfLength の中心線分を持ち、
    // その線分をRadiusで膨らませた形状として扱います。
    // したがってCapsuleの全高は 2 * (HalfLength + Radius) です。
    float HalfLength = 0.5f;
};

} // namespace ph
} // namespace Raven
