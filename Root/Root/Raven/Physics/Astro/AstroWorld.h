#pragma once

#include "Raven/Physics/Astro/AstroGravityWorld.h"

namespace Raven
{
class Scene;
}

namespace Raven::ph
{

// 天体力学DomainのScene境界です。重力の計算はAstroGravityWorldが行い、ここでは
// Sceneの剛体からの状態収集と、得た力の剛体への加算だけを担当します。積分はPhysicsWorldが行います。
class AstroWorld : public AstroGravityWorld
{
public:
    void AccumulateGravityForces(Scene& scene, float fixedDeltaTime);
};

} // namespace Raven::ph
