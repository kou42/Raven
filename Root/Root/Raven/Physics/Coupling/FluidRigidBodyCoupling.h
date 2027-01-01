#pragma once

#include <vector>

#include "Raven/Physics/Coupling/FluidCouplingSettings.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Entity.h"

namespace Raven
{
class Scene;

namespace ph
{

class FluidRigidBodyExchangeLog;
class PhysicsWorld;

// ============================================================================
// Fluid <-> Dynamic RigidBody Coupling
// ============================================================================
// ParticleとDynamic RigidBody間で法線衝突、接線Drag、SPH Pressure Reaction、
// 排除Fluid質量に基づくBuoyancyを双方向へ適用します。
// 応答の計算はFluidRigidBodyKernel.hにあり、ここではSceneから対象の剛体を選びます。
// 接触幾何はStatic Couplingと共通化し、SPH Solver自体へScene / RigidBody依存を入れません。
class FluidRigidBodyCoupling
{
public:
    explicit FluidRigidBodyCoupling(
        const FluidRigidBodyCouplingSettings& settings = FluidRigidBodyCouplingSettings{});

    void SetSettings(const FluidRigidBodyCouplingSettings& settings);
    const FluidRigidBodyCouplingSettings& GetSettings() const { return m_Settings; }

    void ResolveScene(
        Scene& scene,
        PhysicsWorld& physicsWorld,
        std::vector<FluidParticle>& particles,
        float deltaTime = 0.0f);

    // Self Testや将来Broad Phase候補から直接呼べる単一Body版です。
    bool ResolveParticleAgainstRigidBody(
        Scene& scene,
        PhysicsWorld& physicsWorld,
        Entity entity,
        FluidParticle& particle,
        const TransformComponent& transform,
        RigidBodyComponent& rigidBody,
        const ColliderComponent& collider,
        float deltaTime = 0.0f);

    // 適用した交換を記録する。nullptrなら記録しない。非所有なので、破棄前に設定を外す。
    void SetExchangeLog(FluidRigidBodyExchangeLog* pLog) { m_pExchangeLog = pLog; }

    const FluidRigidBodyCouplingStatistics& GetLastStatistics() const
    {
        return m_LastStatistics;
    }

private:
    FluidRigidBodyCouplingSettings m_Settings{};
    FluidRigidBodyCouplingStatistics m_LastStatistics{};
    FluidRigidBodyExchangeLog* m_pExchangeLog = nullptr;
};

} // namespace ph
} // namespace Raven
