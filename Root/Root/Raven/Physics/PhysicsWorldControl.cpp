#include "Raven/Physics/PhysicsWorld.h"

#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Entity.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
namespace ph
{
namespace
{
// Entity生存とComponent存在を同時に満たす場合のみポインタを返します。
// 制御APIから破棄済みEntityへアクセスしてしまう事故を防ぐための共通入口です。
RigidBodyComponent* TryGetAliveRigidBody(Scene& scene, Entity entity)
{
    if (!scene.IsEntityAlive(entity)) return nullptr;
    return scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
}

const RigidBodyComponent* TryGetAliveRigidBody(const Scene& scene, Entity entity)
{
    if (!scene.IsEntityAlive(entity)) return nullptr;
    return scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
}

// TeleportやImpulse系APIでTransformを安全に取得するための補助です。
TransformComponent* TryGetAliveTransform(Scene& scene, Entity entity)
{
    if (scene.IsEntityAlive(entity) == false || scene.EvaluateWorldTransforms() == false)
    {
        return nullptr;
    }
    return scene.TryGetComponent<TransformComponent>(entity.GetIndex());
}

// 外部入力で速度/力が入った剛体は即起床させ、次stepで確実に解かせます。
void WakeRigidBody(RigidBodyComponent& rigidBody)
{
    rigidBody.IsSleeping = false;
    rigidBody.SleepTimer = 0.0f;
}
} // namespace

void PhysicsWorld::AddTorque(Scene& scene, Entity entity, const math::Vec3& torque)
{
    RigidBodyComponent* rigidBody = TryGetAliveRigidBody(scene, entity);
    if (rigidBody == nullptr || rigidBody->Type != BodyType::Dynamic || rigidBody->InverseMass <= 0.0f)
        return;

    if ((UsesShapeCenter(rigidBody) || rigidBody->IsCenterOfMassBlocked())
        && (IsCenterOfMassBodyAvailable(scene, entity, rigidBody) == false
            || IsFiniteCenterOfMassVector(torque) == false))
    {
        return;
    }
    WakeRigidBody(*rigidBody);
    // Torqueは1 step分を蓄積し、ApplyForces内で
    // deltaOmega = I_world^-1 * Torque * dt として積分されます。
    // ゲーム側は「毎フレーム加えるトルク」を与えるだけでよく、
    // 時間積分の整合性はPhysicsWorld側で担保します。
    rigidBody->Torque += torque;
}

bool PhysicsWorld::AddTorquePair(Scene& scene, Entity parent, Entity child, const math::Vec3& childTorque)
{
    if (parent == child || IsFiniteCenterOfMassVector(childTorque) == false)
    {
        return false;
    }
    auto* pParent = TryGetAliveRigidBody(scene, parent);
    auto* pChild = TryGetAliveRigidBody(scene, child);
    auto canApply = [&](Entity entity, const RigidBodyComponent* pBody, const math::Vec3& torque) {
        if (pBody == nullptr)
        {
            return false;
        }
        if (pBody->Type != BodyType::Dynamic)
        {
            return true;
        }
        return pBody->InverseMass > 0.0f &&
            ((UsesShapeCenter(pBody) == false && pBody->IsCenterOfMassBlocked() == false) ||
             IsCenterOfMassBodyAvailable(scene, entity, pBody)) &&
            IsFiniteCenterOfMassVector(pBody->Torque + torque);
    };
    const math::Vec3 parentTorque = childTorque * -1.0f;
    if (canApply(parent, pParent, parentTorque) == false || canApply(child, pChild, childTorque) == false)
    {
        return false;
    }
    // 片側の検証失敗で他方だけに反作用が残ることを防ぎます。
    if (pParent->Type == BodyType::Dynamic)
    {
        WakeRigidBody(*pParent);
        pParent->Torque += parentTorque;
    }
    if (pChild->Type == BodyType::Dynamic)
    {
        WakeRigidBody(*pChild);
        pChild->Torque += childTorque;
    }
    return true;
}

void PhysicsWorld::AddImpulseAtPoint(Scene& scene, Entity entity, const math::Vec3& impulse,
    const math::Vec3& worldPoint)
{
    RigidBodyComponent* rigidBody = TryGetAliveRigidBody(scene, entity);
    TransformComponent* transform = TryGetAliveTransform(scene, entity);
    ColliderComponent* collider = scene.IsEntityAlive(entity)
        ? scene.TryGetComponent<ColliderComponent>(entity.GetIndex()) : nullptr;

    if (rigidBody == nullptr || transform == nullptr || collider == nullptr
        || rigidBody->Type != BodyType::Dynamic || rigidBody->InverseMass <= 0.0f)
        return;

    if ((UsesShapeCenter(rigidBody) || rigidBody->IsCenterOfMassBlocked())
        && (IsCenterOfMassBodyAvailable(scene, entity, rigidBody) == false
            || IsFiniteCenterOfMassVector(impulse) == false || IsFiniteCenterOfMassVector(worldPoint) == false))
    {
        return;
    }
    WakeRigidBody(*rigidBody);
    EnsurePhysicsOrientation(*transform, *rigidBody);

    // Linear impulseは通常のAddImpulseと同じです。
    rigidBody->LinearVelocity += impulse * rigidBody->InverseMass;

    // ------------------------------------------------------------------------
    // Angular impulse
    // ------------------------------------------------------------------------
    // r: 剛体重心からImpulse作用点までのworld-space腕ベクトル
    // L = r x J: Impulseによる角運動量変化
    // deltaOmega = I_world^-1 * L
    //
    // 作用点が重心ならr=0となり角速度は変化しません。箱の端を押す・爆発で
    // オブジェクトを回す、といったゲーム側の操作をCollision Solverと同じ式で扱えます。
    const math::Vec3 r = worldPoint - GetWorldCenterOfMass(rigidBody, *transform, collider);
    const math::Vec3 angularImpulse = math::Vec3::Cross(r, impulse);
    const math::Mat3 inverseInertia = ComputeWorldInverseInertia(transform, rigidBody, collider);
    rigidBody->AngularVelocity += inverseInertia * angularImpulse;
}

void PhysicsWorld::AddAngularImpulse(Scene& scene, Entity entity, const math::Vec3& angularImpulse)
{
    RigidBodyComponent* pBody = TryGetAliveRigidBody(scene, entity);
    TransformComponent* pTransform = TryGetAliveTransform(scene, entity);
    const ColliderComponent* pCollider = scene.IsEntityAlive(entity)
        ? scene.TryGetComponent<ColliderComponent>(entity.GetIndex()) : nullptr;
    if (pBody == nullptr || pTransform == nullptr || pCollider == nullptr
        || pBody->Type != BodyType::Dynamic || pBody->InverseMass <= 0.0f)
    {
        return;
    }
    if ((UsesShapeCenter(pBody) || pBody->IsCenterOfMassBlocked())
        && (IsCenterOfMassBodyAvailable(scene, entity, pBody) == false
            || IsFiniteCenterOfMassVector(angularImpulse) == false))
    {
        return;
    }
    WakeRigidBody(*pBody);
    EnsurePhysicsOrientation(*pTransform, *pBody);
    pBody->AngularVelocity += ComputeWorldInverseInertia(pTransform, pBody, pCollider) * angularImpulse;
}

void PhysicsWorld::SetLinearVelocity(Scene& scene, Entity entity, const math::Vec3& velocity)
{
    // 速度を直接上書きする制御API。動的剛体は即起床して次stepへ反映します。
    RigidBodyComponent* rigidBody = TryGetAliveRigidBody(scene, entity);
    if (rigidBody == nullptr || rigidBody->Type == BodyType::Static) return;
    if ((UsesShapeCenter(rigidBody) || rigidBody->IsCenterOfMassBlocked())
        && (IsCenterOfMassBodyAvailable(scene, entity, rigidBody) == false
            || IsFiniteCenterOfMassVector(velocity) == false))
    {
        return;
    }
    rigidBody->LinearVelocity = velocity;
    if (rigidBody->Type == BodyType::Dynamic) WakeRigidBody(*rigidBody);
}

math::Vec3 PhysicsWorld::GetLinearVelocity(const Scene& scene, Entity entity) const
{
    // 無効Entityはゼロ速度を返し、呼び出し側の分岐負担を減らします。
    const RigidBodyComponent* rigidBody = TryGetAliveRigidBody(scene, entity);
    return rigidBody ? rigidBody->LinearVelocity : math::Vec3{};
}

void PhysicsWorld::Teleport(Scene& scene, Entity entity, const math::Vec3& position)
{
    // 位置を瞬間移動で更新。補間ではなく即時反映なので、
    // リスポーンやワープ用途で使う想定です。
    TransformComponent* transform = TryGetAliveTransform(scene, entity);
    if (transform == nullptr)
    {
        return;
    }
    TransformComponent target = *transform;
    auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if ((UsesShapeCenter(pBody) || (pBody != nullptr && pBody->IsCenterOfMassBlocked()))
        && (IsCenterOfMassBodyAvailable(scene, entity, pBody) == false
            || IsFiniteCenterOfMassVector(position) == false))
    {
        return;
    }
    target.Position = position;
    if (scene.SetWorldTransform(entity.GetHandle(), target) == false)
    {
        return;
    }

    RigidBodyComponent* rigidBody = scene.TryGetComponent<RigidBodyComponent>(entity.GetIndex());
    if (UsesShapeCenter(rigidBody))
    {
        InvalidateCenterOfMassContacts(entity);
    }
    if (rigidBody != nullptr && rigidBody->Type == BodyType::Dynamic) WakeRigidBody(*rigidBody);
}

void PhysicsWorld::MovePosition(Scene& scene, Entity entity, const math::Vec3& position)
{
    // Kinematic専用: 速度解法に任せずゲーム側が直接位置をドライブします。
    TransformComponent* transform = TryGetAliveTransform(scene, entity);
    RigidBodyComponent* rigidBody = TryGetAliveRigidBody(scene, entity);
    if (transform == nullptr || rigidBody == nullptr || rigidBody->Type != BodyType::Kinematic
        || UsesShapeCenter(rigidBody) || rigidBody->IsCenterOfMassBlocked())
    {
        return;
    }
    TransformComponent target = *transform;
    target.Position = position;
    scene.SetWorldTransform(entity.GetHandle(), target);
}

} // namespace ph
} // namespace Raven
