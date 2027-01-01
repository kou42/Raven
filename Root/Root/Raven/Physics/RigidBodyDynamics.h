#pragma once

#include "Raven/Physics/CenterOfMassIntegration.h"
#include "Raven/Physics/Collision/OBB.h"
#include "Raven/Physics/RigidBody/RigidBodyKernel.h"
#include "Raven/Scene/Components.h"

namespace Raven::ph
{

// ============================================================================
// Component -> Scene非依存の剛体計算
// ============================================================================
// 計算はRigidBody/RigidBodyKernel.hにあります。このヘッダーは従来のinclude入口として残し、
// TransformComponentとColliderComponentを受け取る関数だけを置きます。

inline void EnsurePhysicsOrientation(
    const TransformComponent& transform,
    RigidBodyComponent& body)
{
    EnsurePhysicsOrientation(transform.Rotation, body);
}

inline void IntegratePhysicsOrientation(
    TransformComponent& transform,
    RigidBodyComponent& body,
    float dt)
{
    IntegratePhysicsOrientation(transform.Rotation, body, dt);
}

inline math::Mat3 ComputeWorldInverseInertia(
    const TransformComponent* transform,
    const RigidBodyComponent* body,
    const ColliderComponent* collider)
{
    if (transform == nullptr)
    {
        return ComputeLocalInverseInertia(body, collider);
    }
    return ComputeWorldInverseInertia(transform->Rotation, body, collider);
}

inline bool UsesShapeCenter(const RigidBodyComponent* pBody)
{
    return pBody != nullptr && pBody->GetCenterOfMassMode() == CenterOfMassMode::ShapeCenter;
}

inline math::Vec3 GetWorldCenterOfMass(const RigidBodyComponent* pBody, const TransformComponent& transform,
    const ColliderComponent* pCollider)
{
    if (UsesShapeCenter(pBody) && pCollider != nullptr)
    {
        return transform.Position + ResolveShapeCenterOffset(*pBody, transform, *pCollider);
    }
    return transform.Position;
}

inline void SetOriginFromCenter(TransformComponent& transform, const RigidBodyComponent& body,
    const ColliderComponent& collider, const math::Vec3& center)
{
    transform.Position = center - ResolveShapeCenterOffset(body, transform, collider);
}

// Componentを指すViewです。pTransform以外はnullptrでも構いません。参照先の寿命はSceneが管理します。
inline RigidBodyView MakeRigidBodyView(TransformComponent& transform, RigidBodyComponent* pBody,
    const ColliderComponent* pCollider)
{
    RigidBodyView view{};
    view.pPosition = &transform.Position;
    view.pRotation = &transform.Rotation;
    view.pState = pBody;
    view.pShape = pCollider;
    view.CenterMode = UsesShapeCenter(pBody) ? CenterOfMassMode::ShapeCenter : CenterOfMassMode::LegacyOrigin;
    return view;
}

// 既存3引数APIはTransform原点基準の速度場専用。
inline math::Vec3 GetVelocityAtPoint(
    const RigidBodyComponent* body,
    const TransformComponent* transform,
    const math::Vec3& worldPoint)
{
    // 剛体上の任意点速度 v = v_linear + omega x r
    if (body == nullptr || transform == nullptr)
    {
        return math::Vec3{};
    }
    const math::Vec3 r = worldPoint - transform->Position;
    return body->LinearVelocity + math::Vec3::Cross(body->AngularVelocity, r);
}

inline math::Vec3 GetVelocityAtPoint(const RigidBodyComponent* pBody, const TransformComponent* pTransform,
    const ColliderComponent* pCollider, const math::Vec3& worldPoint)
{
    if (pBody == nullptr || pTransform == nullptr)
    {
        return {};
    }
    return GetVelocityAtPoint(pBody, GetWorldCenterOfMass(pBody, *pTransform, pCollider), worldPoint);
}

} // namespace Raven::ph
