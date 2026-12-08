#pragma once

#include "Raven/Physics/Conservation/MassProperties/MassProperties.h"

namespace Raven
{
struct RigidBodyComponent;
struct ColliderComponent;
}

namespace Raven::math
{
struct Mat3;
}

namespace Raven::ph
{
enum class CapsuleInertiaModel
{
    LegacyCylinder,
    Exact
};

// 形状中心を原点としたSI質量特性。可動性、Offset、Transformには依存しない。
conservation::MassPropertiesResult ComputeRigidBodyMassProperties(
    const RigidBodyComponent* pBody, const ColliderComponent* pCollider,
    CapsuleInertiaModel capsuleModel = CapsuleInertiaModel::LegacyCylinder);

// 旧Solverの軸ごとのゼロ判定・丸めを照合し、適合した中心一致Box/Sphereだけを置換する。
math::Mat3 ResolveCenteredInverseInertia(
    const RigidBodyComponent& body, const ColliderComponent& collider, const math::Mat3& legacy);
}
