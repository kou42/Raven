#include "Raven/Physics/RigidBodyConservation.h"

#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/RigidBodyMassProperties.h"
#include "Raven/Scene/Scene.h"

#include <cmath>

namespace Raven::ph
{
namespace
{
using Quantity = conservation::ConservedQuantity;
using Vector = conservation::ConservationVector3;
using Validity = conservation::ConservationValidity;
using Error = RigidBodyObservationError;
using Term = conservation::EnergyTerm;

// 量の定義は形状やEntityのIDとは独立。異なる慣性モデルを同じL/Kとして比較させない。
constexpr std::uint64_t RigidDefinition = 1;
constexpr std::uint64_t LegacyCapsuleDefinition = 2;
constexpr double RotationTolerance = 1e-8;

Vector ToVector(const math::Vec3& value)
{
    return {value.x, value.y, value.z};
}

Vector Multiply(const conservation::SymmetricInertiaTensor& inertia, Vector value)
{
    return {
        inertia.m_XX * value.m_X + inertia.m_XY * value.m_Y + inertia.m_XZ * value.m_Z,
        inertia.m_XY * value.m_X + inertia.m_YY * value.m_Y + inertia.m_YZ * value.m_Z,
        inertia.m_XZ * value.m_X + inertia.m_YZ * value.m_Y + inertia.m_ZZ * value.m_Z
    };
}

double Dot(Vector a, Vector b)
{
    return a.m_X * b.m_X + a.m_Y * b.m_Y + a.m_Z * b.m_Z;
}

conservation::InertiaTensorResult WorldInertia(const RigidBodyComponent& body,
    const TransformComponent& transform, const conservation::SymmetricInertiaTensor& local)
{
    // Quaternionが正本。未初期化でもEnsurePhysicsOrientationは呼ばず、Eulerの互換順だけを使う。
    const math::Quat pose = body.OrientationInitialized
        ? body.Orientation : PhysicsOrientationFromEuler(transform.Rotation);
    const float length = pose.LengthSq();
    if (std::isfinite(length) == false || length <= 1e-12f)
    {
        return {std::isfinite(length) ? Validity::InvalidInput : Validity::NonFinite, std::nullopt};
    }
    // floatの回転行列を直接渡すと直交性の検査を満たせない。doubleで正規化してからR I Rᵀを作る。
    const math::DQuat orientation{pose.x, pose.y, pose.z, pose.w};
    const auto matrix = orientation.Normalized().ToMat3();
    conservation::Rotation3 rotation;
    for (std::size_t row = 0; row < 3; ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            rotation.m_Rows[row][column] = matrix[row][column];
        }
    }
    return conservation::RotateInertia(local, rotation, RotationTolerance);
}
}

RigidBodyObservation ObserveRigidBody(const Scene& scene, Entity entity,
    const conservation::ConservationObservationStamp& stamp, std::uint64_t membershipGeneration,
    conservation::ConservationCollector& collector)
{
    RigidBodyObservation observation;
    const auto reject = [&](Error error, bool isUnsupported)
    {
        constexpr Quantity unsupported[] = {Quantity::Mass, Quantity::LinearMomentum,
            Quantity::AngularMomentum, Quantity::Energy};
        conservation::ConservationSelection selection{stamp, membershipGeneration, {}, {}, {}};
        if (isUnsupported)
        {
            selection.m_Unsupported = unsupported;
        }
        observation.m_Snapshot = collector.Collect(selection, {});
        observation.m_Error = error;
        return observation;
    };
    if (scene.IsEntityAlive(entity) == false)
    {
        return reject(Error::MissingEntity, false);
    }
    const auto index = entity.GetIndex();
    const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(index);
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(index);
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(index);
    if (pBody == nullptr || pTransform == nullptr || pCollider == nullptr)
    {
        return reject(Error::MissingComponents, false);
    }
    if (pBody->Type != BodyType::Dynamic)
    {
        return reject(Error::UnsupportedBodyType, true);
    }
    if (pCollider->IsTrigger || (pCollider->Type != ColliderType::Box && pCollider->Type != ColliderType::Sphere
        && pCollider->Type != ColliderType::Capsule))
    {
        return reject(Error::UnsupportedShape, true);
    }
    if (scene.GetEntityParent(entity.GetHandle()) || scene.GetEntityChildren(entity.GetHandle()).empty() == false
        || scene.HasComponent<LocalTransformComponent>(index)
        || scene.HasComponent<AnimatorComponent>(index))
    {
        return reject(Error::UnsupportedHierarchy, true);
    }
    // LegacyOriginの速度を偏心した重心の速度として使うと、並進と自転の寄与を取り違える。
    if (pBody->IsCenterOfMassBlocked() || (UsesShapeCenter(pBody) == false && pCollider->Offset != math::Vec3{}))
    {
        return reject(Error::InvalidCenterOfMass, false);
    }

    // 物理質量は逆質量から求めない。逆質量の不整合は同じ剛体を測定できない設定として扱う。
    if (std::isfinite(pBody->InverseMass) == false || pBody->InverseMass <= 0.0f
        || std::abs(static_cast<double>(pBody->Mass) * pBody->InverseMass - 1.0) > 1e-6)
    {
        return reject(Error::InvalidMassProperties, false);
    }
    const auto properties = ComputeRigidBodyMassProperties(pBody, pCollider);
    if (properties.m_Validity != Validity::Valid || properties.m_Value.has_value() == false)
    {
        return reject(Error::InvalidMassProperties, false);
    }
    const auto& massProperties = *properties.m_Value;
    const auto definition = pCollider->Type == ColliderType::Capsule ? LegacyCapsuleDefinition : RigidDefinition;
    const auto expected = [&](Quantity quantity, std::uint64_t model, Term term = Term::Total)
    {
        return conservation::ExpectedContribution{{index, index, quantity, term},
            entity.GetGeneration(), stamp.m_StateGeneration, model};
    };
    const conservation::ExpectedContribution keys[] = {
        expected(Quantity::Mass, RigidDefinition), expected(Quantity::LinearMomentum, RigidDefinition),
        expected(Quantity::AngularMomentum, definition), expected(Quantity::Energy, definition, Term::Kinetic)
    };
    const auto measure = [&](std::size_t slot, conservation::ObservationValue value, Validity validity)
    {
        return conservation::ConservationContribution{keys[slot], stamp, value, validity};
    };
    const auto& velocity = pBody->LinearVelocity;
    const auto& angular = pBody->AngularVelocity;
    const bool hasVelocity = IsFiniteCenterOfMassVector(velocity);
    const bool hasAngular = IsFiniteCenterOfMassVector(angular);
    const bool hasPose = IsFiniteCenterOfMassVector(pTransform->Position)
        && IsFiniteCenterOfMassVector(pTransform->Rotation) && IsFiniteCenterOfMassVector(pTransform->Scale);
    const auto inertia = hasPose ? WorldInertia(*pBody, *pTransform, massProperties.m_InertiaAtCenter)
        : conservation::InertiaTensorResult{Validity::NonFinite, std::nullopt};
    if (hasVelocity == false || hasAngular == false)
    {
        observation.m_Error = Error::InvalidVelocity;
    }
    else if (inertia.m_Validity != Validity::Valid)
    {
        observation.m_Error = Error::InvalidPose;
    }
    else if (scene.GetPhysicsWorld().IsCenterOfMassBodyAvailable(scene, entity, pBody) == false)
    {
        return reject(Error::InvalidCenterOfMass, false);
    }
    const double mass = massProperties.m_Mass;
    const Vector momentum = hasVelocity ? Vector{mass * velocity.x, mass * velocity.y, mass * velocity.z} : Vector{};
    const auto momentumValidity = hasVelocity ? Validity::Valid : Validity::NonFinite;
    const auto rotationalValidity = hasAngular ? inertia.m_Validity : Validity::NonFinite;
    Vector spin;
    if (rotationalValidity == Validity::Valid)
    {
        observation.m_WorldInertia = *inertia.m_Value;
        spin = Multiply(*inertia.m_Value, ToVector(angular));
    }
    Vector angularMomentum;
    if (rotationalValidity == Validity::Valid && hasVelocity)
    {
        const auto center = GetWorldCenterOfMass(pBody, *pTransform, pCollider);
        if (IsFiniteCenterOfMassVector(center) == false)
        {
            return reject(Error::InvalidPose, false);
        }
        observation.m_Center = ToVector(center);
        const auto& origin = stamp.m_Context.m_AngularMomentumOrigin;
        const Vector r{center.x - origin.m_X, center.y - origin.m_Y, center.z - origin.m_Z};
        // rとPは同じworld軸。原点を移した場合も自転項は変わらない。
        angularMomentum = {
            r.m_Y * momentum.m_Z - r.m_Z * momentum.m_Y + spin.m_X,
            r.m_Z * momentum.m_X - r.m_X * momentum.m_Z + spin.m_Y,
            r.m_X * momentum.m_Y - r.m_Y * momentum.m_X + spin.m_Z
        };
    }
    const auto combinedValidity = hasVelocity ? rotationalValidity : Validity::NonFinite;
    const double kinetic = combinedValidity == Validity::Valid
        ? 0.5 * (Dot(ToVector(velocity), momentum) + Dot(ToVector(angular), spin)) : 0.0;
    const conservation::ConservationContribution values[] = {
        measure(0, mass, Validity::Valid), measure(1, momentum, momentumValidity),
        measure(2, angularMomentum, combinedValidity), measure(3, kinetic, combinedValidity)
    };
    observation.m_Snapshot = collector.Collect({stamp, membershipGeneration, keys, {}, {}}, values);
    if (observation.m_Error == Error::None && observation.m_Snapshot.GetError() != conservation::CollectionError::None)
    {
        observation.m_Error = Error::InvalidObservation;
    }
    return observation;
}
}
