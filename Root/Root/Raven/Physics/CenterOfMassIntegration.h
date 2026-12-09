#pragma once

#include "Raven/Math/MathVector.h"

namespace Raven
{
struct ColliderComponent;
struct RigidBodyComponent;
struct TransformComponent;

namespace ph
{
enum class CenterOfMassMode
{
    LegacyOrigin,
    ShapeCenter
};

enum class CenterOfMassChangeResult
{
    Applied,
    NotManaged,
    InvalidConfiguration,
    PendingForces,
    DuringStep
};

// Transformは描画・衝突形状の原点。SphereのOffsetだけはworld軸に固定される。
math::Vec3 ResolveShapeCenterOffset(
    const RigidBodyComponent& body, const TransformComponent& transform, const ColliderComponent& collider);
}
}
