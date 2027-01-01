#pragma once

#include <span>
#include <vector>

#include "Raven/Physics/Coupling/FluidCouplingSettings.h"
#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Physics/RigidBody/RigidBodyHandle.h"

namespace Raven::ph
{
struct FluidCouplingBinding;
class RigidBodyWorld;

// 交換の記録と台帳で、剛体を区別するための番号へ変換します。
ExchangeBodyId ToExchangeBodyId(RigidBodyId id);

// ============================================================================
// FluidRigidBodyWorldCoupling
// ============================================================================
// 流体粒子と独立したRigidBodyWorldの剛体の間で、衝突、圧力、浮力、抗力を双方向へ適用します。
// 計算はSceneのFluidStaticColliderCoupling / FluidRigidBodyCouplingと共通です。
//
// 対象はTriggerではないSphereとBoxです。Staticの剛体は境界、Dynamicの剛体は双方向の相手として扱います。
// Kinematic、Plane、Capsule、StaticMesh、SDFの境界は対象外で、粒子は通り抜けます。
class FluidRigidBodyWorldCoupling
{
public:
    // 1つの流体を、番号順に全Static、続けて全Dynamicの剛体と解決します。統計は加算します。
    // 呼ぶたびに力積を適用するため、1 Stepに1つの粒子配列へ1回だけ呼んでください。
    //
    // falseは、粒子に非有限値があるか、剛体が力積を受け取れなかったことを表します。前者は何も変更しません。
    // 後者は途中までの変更が残ります。粒子と剛体のどちらも、正しい状態として使わないでください。
    bool Resolve(RigidBodyWorld& world, const FluidCouplingBinding& binding, float deltaTime,
        FluidRigidBodyExchangeLog* pExchangeLog = nullptr);

    void ResetStatistics();
    const FluidStaticColliderCouplingStatistics& GetStaticStatistics() const { return m_StaticStatistics; }
    const FluidRigidBodyCouplingStatistics& GetRigidBodyStatistics() const { return m_RigidBodyStatistics; }

private:
    FluidStaticColliderCouplingStatistics m_StaticStatistics{};
    FluidRigidBodyCouplingStatistics m_RigidBodyStatistics{};
    std::vector<RigidBodyId> m_Bodies;
};

// 位置、速度、圧力、質量がすべて有限ならtrueです。
bool HasFiniteFluidParticles(std::span<const FluidParticle> particles);

} // namespace Raven::ph
