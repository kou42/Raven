#pragma once

#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Scene/Entity.h"

namespace Raven
{
class Scene;
}

// SceneのEntityと、Sceneに依存しない交換の記録をつなぐ。
namespace Raven::ph
{
ExchangeBodyId ToExchangeBodyId(EntityHandle entity);

// 力積の適用を挟んで呼び、剛体が実際に受け取った量を前後の状態から求められるようにする。
RigidBodyImpulseSample BeginRigidBodyImpulse(const Scene& scene, EntityHandle entity);
// BeginRigidBodyImpulse()と同じSceneを渡す。
void EndRigidBodyImpulse(const Scene& scene, RigidBodyImpulseSample& sample);
}
