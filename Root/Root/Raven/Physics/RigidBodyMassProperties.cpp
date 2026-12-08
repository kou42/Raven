#include "Raven/Physics/RigidBodyMassProperties.h"

#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"
#include "Raven/Scene/Components.h"

#include <array>
#include <cmath>
#include <limits>

namespace Raven::ph
{
namespace
{
using Validity = conservation::ConservationValidity;

bool ConvertCompatibleAxis(double inertia, float legacy, float& candidate)
{
    constexpr float LegacyCutoff = 1.0e-12f;
    constexpr double RelativeTolerance = 8.0 * std::numeric_limits<float>::epsilon();
    if (std::isfinite(inertia) == false || inertia <= 0.0
        || inertia > static_cast<double>(std::numeric_limits<float>::max())
        || std::isfinite(legacy) == false)
    {
        return false;
    }
    const bool isActive = static_cast<float>(inertia) > LegacyCutoff;
    if (isActive != (legacy > 0.0f))
    {
        return false;
    }
    candidate = isActive ? static_cast<float>(1.0 / inertia) : 0.0f;
    if (isActive && candidate <= 0.0f)
    {
        return false;
    }
    return std::abs(static_cast<double>(candidate) - legacy) <= RelativeTolerance * std::abs(legacy);
}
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

math::Mat3 ResolveCenteredInverseInertia(
    const RigidBodyComponent& body, const ColliderComponent& collider, const math::Mat3& legacy)
{
    // 呼び出し元で既存Dynamic gateとOffset判定を通った場合でも、NaN等は旧経路に残す。
    if (std::isfinite(body.InverseMass) == false)
    {
        return legacy;
    }
    const auto result = ComputeRigidBodyMassProperties(&body, &collider);
    if (result.m_Value.has_value() == false)
    {
        return legacy;
    }

    const auto& inertia = result.m_Value->m_InertiaAtCenter;
    math::Mat3 candidate{};
    if (collider.Type == ColliderType::Sphere)
    {
        if (ConvertCompatibleAxis(inertia.m_XX, legacy[0][0], candidate[0][0]) == false)
        {
            return legacy;
        }
        candidate[1][1] = candidate[0][0];
        candidate[2][2] = candidate[0][0];
        return candidate;
    }

    if (ConvertCompatibleAxis(inertia.m_XX, legacy[0][0], candidate[0][0]) == false
        || ConvertCompatibleAxis(inertia.m_YY, legacy[1][1], candidate[1][1]) == false
        || ConvertCompatibleAxis(inertia.m_ZZ, legacy[2][2], candidate[2][2]) == false)
    {
        return legacy;
    }
    return candidate;
}
}
