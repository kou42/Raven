#pragma once

#include <span>

#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/Coupling/FluidColliderContact.h"
#include "Raven/Physics/Coupling/FluidCouplingSettings.h"
#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Physics/RigidBody/RigidBodyShape.h"

namespace Raven::ph
{

// ============================================================================
// Fluid <-> RigidBody Kernel
// ============================================================================
// 流体粒子と剛体の1組の応答です。SceneのCouplingと、独立したRigidBodyWorldのCouplingが同じ計算を使います。
// どの剛体を対象にするか（種別、Trigger、無効化の判定）は呼び出し側が決めます。
// 対応する形状はSphereとBoxだけです。

// 1回の呼び出しの間だけ借りる参照です。Settingsは ClampFluidCouplingSettings() を通した値を渡してください。
// 統計は加算するだけなので、初期化は呼び出し側が行います。pExchangeLogがnullptrなら記録しません。
struct FluidRigidBodyKernelContext
{
    const FluidRigidBodyCouplingSettings& Settings;
    FluidRigidBodyCouplingStatistics& Statistics;
    FluidRigidBodyExchangeLog* pExchangeLog = nullptr;
    float DeltaTime = 0.0f;
};

struct FluidStaticKernelContext
{
    const FluidStaticColliderCouplingSettings& Settings;
    FluidStaticColliderCouplingStatistics& Statistics;
    FluidRigidBodyExchangeLog* pExchangeLog = nullptr;
};

// TBodyは1つのDynamic剛体の読み書きです。力積を加えるたびに状態が変わるため、値は毎回読み直します。
//   ShapePose GetPose() const;                    const RigidBodyShape& GetShape() const;
//   float GetRestitution() const;                 float GetInverseMass() const;
//   math::Vec3 GetLinearVelocity() const;         math::Vec3 GetAngularVelocity() const;
//   math::Vec3 GetCenterOfMass() const;           math::Mat3 GetWorldInverseInertia() const;
//   math::Vec3 GetGravity() const;                // 浮力だけが使う
//   void AddImpulseAtPoint(const math::Vec3& impulse, const math::Vec3& worldPoint);
//   void AddAngularImpulse(const math::Vec3& angularImpulse);
//   RigidBodyImpulseSample BeginSample() const;   void EndSample(RigidBodyImpulseSample& sample) const;
// 剛体の型を仮想関数で統一しないのは、粒子ごとの呼び出しのコストと、剛体側の所有の形を変えないためです。

// 接触しなければfalseを返し、粒子と剛体を変更しません。
template <typename TBody>
bool ResolveFluidParticleAgainstBody(const FluidRigidBodyKernelContext& context, FluidParticle& particle, TBody& body);

// 形状を粒子半径だけ広げたAABBで遠い粒子を除き、配列の順に解決します。
template <typename TBody>
void ResolveFluidParticlesAgainstBody(const FluidRigidBodyKernelContext& context,
    std::span<FluidParticle> particles, TBody& body);

// 動かない形状との応答です。位置の補正と法線方向の速度だけを粒子へ適用します。
void ResolveFluidStaticVelocity(FluidParticle& particle, const math::Vec3& outwardNormal,
    float particleRestitution, float colliderRestitution);
bool ResolveFluidParticleAgainstStaticShape(const FluidStaticColliderCouplingSettings& settings,
    FluidParticle& particle, const ShapePose& pose, const RigidBodyShape& shape, float colliderRestitution);
void ResolveFluidParticlesAgainstStaticShape(const FluidStaticKernelContext& context,
    std::span<FluidParticle> particles, const ShapePose& pose, const RigidBodyShape& shape,
    float colliderRestitution, ExchangeBodyId bodyId);

// 動かない形状から粒子が受け取った量を記録します。pLogがnullptrなら何もしません。
void RecordFluidStaticExchange(FluidRigidBodyExchangeLog* pLog, ExchangeBodyId bodyId,
    const FluidParticle& particle, const FluidParticleMotion& before);

namespace detail
{
float ComputeDirectionalEffectiveInverseMass(float particleInverseMass, float bodyInverseMass,
    const math::Mat3& bodyInverseInertia, const math::Vec3& leverArm, const math::Vec3& direction);
float ComputeDisplacedFluidFraction(float penetrationDepth, float particleRadius);
}

} // namespace Raven::ph

#include "Raven/Physics/Coupling/FluidRigidBodyKernel.inl"
