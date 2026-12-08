#pragma once

#include "Raven/Physics/Conservation/MassProperties/MassProperties.h"

namespace Raven
{
struct RigidBodyComponent;
struct ColliderComponent;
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

}
