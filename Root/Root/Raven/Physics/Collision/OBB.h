#pragma once

#include <algorithm>
#include <cmath>

// OBB本体と演算はSceneに依存しないOBBGeometry.hにあります。
// このヘッダーは従来のinclude入口として残し、Componentからの構築だけを加えます。
#include "Raven/Math/MathUtility.h"
#include "Raven/Physics/Collision/ColliderGeometry.h"
#include "Raven/Physics/Collision/Geometry/OBBGeometry.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{

inline bool ComputeBoxOBB(const TransformComponent& transform, const ColliderComponent& collider,
    OBB& outOBB)
{
    if (collider.Type != ColliderType::Box)
    {
        return false;
    }

    return TryBuildOBB(MakeShapePose(transform), collider.Offset, collider.HalfExtents, outOBB);
}

} // namespace Raven::ph
