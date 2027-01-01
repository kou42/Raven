#pragma once

#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/Collision/Geometry/TriangleMeshQuery.h"

namespace Raven
{
struct ColliderComponent;
struct TransformComponent;
}

namespace Raven::ph
{

// ============================================================================
// Component -> Scene非依存の形状
// ============================================================================
// SceneのComponentを、幾何計算が受け取る値と借用Viewへ変換します。
// 計算はGeometry/側に置き、ここでは型の対応と従来のOffset・寸法の規約だけを扱います。

ShapePose MakeShapePose(const TransformComponent& transform);

// Typeが一致しない場合と、半径が0以下の場合はfalseを返します。Offsetは回転させずに加えます。
bool TryMakeSphere(
    const TransformComponent& transform,
    const ColliderComponent& collider,
    SphereGeometry& outSphere);

// Typeが一致しない場合と、PlaneNormalの長さがほぼ0の場合はfalseを返します。
bool TryMakePlane(
    const TransformComponent& transform,
    const ColliderComponent& collider,
    PlaneGeometry& outPlane);

// StaticMeshGeometryがnullptrでないことが前提です。Meshはcolliderが保持するGeometryの借用です。
TriangleMeshInstance MakeTriangleMeshInstance(
    const TransformComponent& transform,
    const ColliderComponent& collider);

} // namespace Raven::ph
