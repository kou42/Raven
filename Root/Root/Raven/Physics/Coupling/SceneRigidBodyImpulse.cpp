#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"

#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
ExchangeBodyId ToExchangeBodyId(EntityHandle entity)
{
    return {entity.m_Index, entity.m_Generation};
}

RigidBodyImpulseSample BeginRigidBodyImpulse(const Scene& scene, EntityHandle entity)
{
    RigidBodyImpulseSample sample;
    sample.m_Body = ToExchangeBodyId(entity);
    if (scene.IsEntityAlive(entity) == false)
    {
        return sample;
    }
    const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(entity.m_Index);
    const auto* pTransform = scene.TryGetComponent<TransformComponent>(entity.m_Index);
    const auto* pCollider = scene.TryGetComponent<ColliderComponent>(entity.m_Index);
    if (pBody == nullptr || pTransform == nullptr || pCollider == nullptr)
    {
        return sample;
    }
    sample.m_HasBody = true;
    sample.m_InverseMass = pBody->InverseMass;
    sample.m_InverseInertia = ComputeWorldInverseInertia(pTransform, pBody, pCollider);
    sample.m_Center = GetWorldCenterOfMass(pBody, *pTransform, pCollider);
    sample.m_Before = {pBody->LinearVelocity, pBody->AngularVelocity};
    sample.m_After = sample.m_Before;
    return sample;
}

void EndRigidBodyImpulse(const Scene& scene, RigidBodyImpulseSample& sample)
{
    if (sample.m_HasBody)
    {
        const auto* pBody = scene.TryGetComponent<RigidBodyComponent>(sample.m_Body.m_Index);
        sample.m_After = {pBody->LinearVelocity, pBody->AngularVelocity};
    }
}
}
