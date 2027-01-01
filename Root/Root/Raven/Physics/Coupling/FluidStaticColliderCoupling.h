#pragma once

#include <vector>

#include "Raven/Physics/Coupling/FluidCouplingSettings.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Scene/Components.h"

namespace Raven
{
class Scene;

namespace ph
{

class FluidRigidBodyExchangeLog;

// ============================================================================
// FluidStaticColliderCoupling
// ============================================================================
// Static Colliderとの応答だけを担当します。接触幾何はFluidColliderContactへ分離し、
// Dynamic RigidBody Couplingと同じSphere / Box判定を共有します。
class FluidStaticColliderCoupling
{
public:
    explicit FluidStaticColliderCoupling(
        const FluidStaticColliderCouplingSettings& settings = FluidStaticColliderCouplingSettings{});

    void SetSettings(const FluidStaticColliderCouplingSettings& settings);
    const FluidStaticColliderCouplingSettings& GetSettings() const { return m_Settings; }

    // RigidBodyを持たないCollider、またはStatic RigidBodyだけを処理します。
    void ResolveScene(Scene& scene, std::vector<FluidParticle>& particles);

    bool ResolveParticleAgainstCollider(
        FluidParticle& particle,
        const TransformComponent& transform,
        const ColliderComponent& collider) const;

    // 適用した交換を記録する。nullptrなら記録しない。非所有なので、破棄前に設定を外す。
    void SetExchangeLog(FluidRigidBodyExchangeLog* pLog) { m_pExchangeLog = pLog; }

    const FluidStaticColliderCouplingStatistics& GetLastStatistics() const
    {
        return m_LastStatistics;
    }

private:
    FluidStaticColliderCouplingSettings m_Settings{};
    FluidStaticColliderCouplingStatistics m_LastStatistics{};
    FluidRigidBodyExchangeLog* m_pExchangeLog = nullptr;
};

} // namespace ph
} // namespace Raven
