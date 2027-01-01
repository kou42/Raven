#pragma once

#include "Raven/Physics/Conservation/MassProperties/MassProperties.h"
#include "Raven/Physics/RigidBody/RigidBodyShape.h"
#include "Raven/Physics/RigidBody/RigidBodyState.h"

namespace Raven::ph
{
enum class CapsuleInertiaModel
{
    LegacyCylinder,
    Exact
};

// SceneのRigidBodyComponentとColliderComponentも、そのまま渡せる。
// 形状中心を原点としたSI質量特性。可動性、Offset、Transformには依存しない。
conservation::MassPropertiesResult ComputeRigidBodyMassProperties(
    const RigidBodyState* pBody, const RigidBodyShape* pCollider,
    CapsuleInertiaModel capsuleModel = CapsuleInertiaModel::LegacyCylinder);

}
