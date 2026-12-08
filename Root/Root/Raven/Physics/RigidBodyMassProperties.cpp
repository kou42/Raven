#include "Raven/Physics/RigidBodyMassProperties.h"

#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{
namespace
{
using Validity = conservation::ConservationValidity;
}

conservation::MassPropertiesResult ComputeRigidBodyMassProperties(
    const RigidBodyComponent* pBody, const ColliderComponent* pCollider, CapsuleInertiaModel capsuleModel)
{
    using namespace conservation;
    if (pBody == nullptr || pCollider == nullptr)
    {
        return { Validity::Missing, std::nullopt };
    }
    const MassInput input{ MassInputKind::Mass, pBody->Mass };
    switch (pCollider->Type)
    {
    case ColliderType::Box:
        return ComputeBoxMassProperties({ pCollider->HalfExtents.x, pCollider->HalfExtents.y, pCollider->HalfExtents.z }, input);
    case ColliderType::Sphere:
        return ComputeSphereMassProperties(pCollider->Radius, input);
    case ColliderType::Capsule:
    {
        if (capsuleModel != CapsuleInertiaModel::Exact && capsuleModel != CapsuleInertiaModel::LegacyCylinder)
        {
            return { Validity::InvalidInput, std::nullopt };
        }
        auto result = ComputeCapsuleMassProperties(pCollider->Radius, pCollider->HalfLength, input);
        if (result.m_Value.has_value() == false || capsuleModel == CapsuleInertiaModel::Exact)
        {
            return result;
        }

        // 体積と質量はCapsuleとして報告する。比較用の慣性だけを既存の全高円柱モデルに置き換える。
        const double radius = pCollider->Radius;
        const double height = 2.0 * (static_cast<double>(pCollider->HalfLength) + radius);
        const double axial = (0.5 * input.m_Value * radius) * radius;
        const double transverse = (input.m_Value / 12.0) * (3.0 * radius * radius + height * height);
        const SymmetricInertiaTensor legacy{ transverse, axial, transverse };
        if (ValidateInertiaTensor(legacy) != Validity::Valid)
        {
            return { Validity::ArithmeticOverflow, std::nullopt };
        }
        result.m_Value->m_InertiaAtCenter = legacy;
        return result;
    }
    default:
        // Plane/StaticMeshには有限の均質プリミティブとしての体積定義がない。
        return { Validity::InvalidInput, std::nullopt };
    }
}

}
