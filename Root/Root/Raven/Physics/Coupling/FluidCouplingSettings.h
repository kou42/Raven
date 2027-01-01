#pragma once

#include <cstdint>

// 流体と剛体の連成の設定と診断値。Scene、Component、剛体の型には依存しない。
namespace Raven::ph
{

struct FluidRigidBodyCouplingSettings
{
    float ParticleRadius = 0.02f;
    float Restitution = 0.0f;

    // 接触しているFluidとRigidBody表面の相対速度を減衰させる係数です。
    // 0で無効、1で1回のCoupling解決時に可能な範囲まで相対接線速度を揃えます。
    float DragCoefficient = 0.0f;

    // SPH Particleが保持する正圧をCollider表面への面圧としてRigidBodyへ返す倍率です。
    // 0で無効です。初版では負圧を吸着へ変換せず0へクランプします。
    float PressureReactionCoefficient = 0.0f;

    // Colliderと重なったFluid Particleの排除質量からArchimedes相当の浮力を構築する倍率です。
    // 0で無効、1を基準値とします。局所排除量はParticle半径とPenetrationDepthから近似します。
    float BuoyancyCoefficient = 0.0f;
};

struct FluidRigidBodyCouplingStatistics
{
    uint64_t DynamicBodyCount = 0u;
    uint64_t CandidatePairCount = 0u;
    uint64_t BroadPhaseRejectedPairCount = 0u;
    uint64_t ResolvedContactCount = 0u;
    uint64_t AppliedImpulseCount = 0u;
    uint64_t AppliedDragImpulseCount = 0u;
    uint64_t AppliedPressureImpulseCount = 0u;
    uint64_t AppliedBuoyancyImpulseCount = 0u;
    float TotalNormalImpulse = 0.0f;
    float TotalDragImpulse = 0.0f;
    float TotalPressureImpulse = 0.0f;
    float TotalBuoyancyImpulse = 0.0f;
    float TotalDisplacedFluidMass = 0.0f;
};

struct FluidStaticColliderCouplingSettings
{
    float ParticleRadius = 0.02f;
    float Restitution = 0.0f;
};

struct FluidStaticColliderCouplingStatistics
{
    uint64_t SupportedColliderCount = 0u;
    uint64_t CandidatePairCount = 0u;
    uint64_t BroadPhaseRejectedPairCount = 0u;
    uint64_t ResolvedContactCount = 0u;
};

// 負の半径や範囲外の係数を、計算で使える範囲へ収めます。非有限値は検査しません。
FluidRigidBodyCouplingSettings ClampFluidCouplingSettings(const FluidRigidBodyCouplingSettings& settings);
FluidStaticColliderCouplingSettings ClampFluidCouplingSettings(const FluidStaticColliderCouplingSettings& settings);

} // namespace Raven::ph
