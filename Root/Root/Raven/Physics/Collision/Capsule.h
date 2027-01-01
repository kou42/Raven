#pragma once

#include <algorithm>
#include <cmath>

// Capsule本体と最近接点の計算はSceneに依存しないCapsuleGeometry.hにあります。
// このヘッダーは従来のinclude入口として残し、Componentからの構築だけを加えます。
#include "Raven/Math/MathUtility.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/Geometry/CapsuleGeometry.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{

inline bool ComputeCapsule(
    const TransformComponent& transform,
    const ColliderComponent& collider,
    Capsule& outCapsule)
{
    if (collider.Type != ColliderType::Capsule)
    {
        return false;
    }

    return TryBuildCapsule(
        MakeShapePose(transform),
        collider.Offset,
        collider.Radius,
        collider.HalfLength,
        outCapsule);
}

} // namespace Raven::ph
