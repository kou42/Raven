#pragma once

#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Collision/Geometry/ShapeGeometry.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Physics/RigidBody/RigidBodyShape.h"

namespace Raven::ph
{

// ============================================================================
// Fluid Collider Contact
// ============================================================================
// Fluid Particleを半径付きSphereとしてColliderへ当てたときの幾何情報です。
// Static / Dynamicの応答方法はCoupling側で分け、接触生成自体は共通化します。
struct FluidColliderContact
{
    // Collider表面からFluid Particle側を向くworld-space法線です。
    math::Vec3 Normal{ 0.0f, 1.0f, 0.0f };

    // Collider表面上の代表接触点です。
    math::Vec3 Point{};

    // 貫通を解消したParticle中心位置です。
    math::Vec3 CorrectedParticlePosition{};

    float PenetrationDepth = 0.0f;
};

// ColliderをParticle半径だけ拡張したworld-space AABBです。
// Scene Couplingは安価な包含判定で遠方Particleを除外してから厳密接触を生成します。
struct FluidColliderBroadPhaseBounds
{
    math::Vec3 Minimum{};
    math::Vec3 Maximum{};

    bool Contains(const math::Vec3& position) const
    {
        return position.x >= Minimum.x && position.x <= Maximum.x
            && position.y >= Minimum.y && position.y <= Maximum.y
            && position.z >= Minimum.z && position.z <= Maximum.z;
    }
};

bool ComputeFluidColliderBroadPhaseBounds(
    float particleRadius,
    const ShapePose& pose,
    const RigidBodyShape& shape,
    FluidColliderBroadPhaseBounds& outBounds);

// 現段階ではSphere / Box Colliderを対象にします。
// Triggerは形状に含まれないため、呼び出し側で対象から外してください。
// 応答を含めない純粋な幾何Queryなので、Static / Dynamic Coupling双方から再利用できます。
bool GenerateFluidParticleColliderContact(
    const FluidParticle& particle,
    float particleRadius,
    const ShapePose& pose,
    const RigidBodyShape& shape,
    FluidColliderContact& outContact);

} // namespace Raven::ph
