#pragma once

#include "Raven/Physics/Electromagnetism/ElectromagneticWorld.h"

namespace Raven
{
class Scene;
}

namespace Raven::ph
{

// 電磁気DomainのScene境界です。力の計算はElectromagneticWorldが行い、ここでは
// 荷電RigidBodyの状態収集と、得た力のRigidBodyComponent::Forceへの加算だけを担当します。
class ElectromagneticSystem : public ElectromagneticWorld
{
public:
    // 登録済みElectric Fieldを重ね合わせ、Scene内の荷電RigidBodyへ F=qE として蓄積します。
    // FieldごとにForceを別々に適用せずEを先に合成することで、電場の重ね合わせ原理を明示します。
    void ApplyElectricFieldForces(Scene& scene) const;

    // 登録済み磁場を重ね合わせ、荷電RigidBodyへF=q(v x B)として蓄積します。
    // 現段階では重心のLinearVelocityを点電荷速度として扱い、角速度や有限電荷分布は考慮しません。
    void ApplyMagneticFieldForces(Scene& scene) const;

    // Boris法による速度変化と等価な力を蓄積します。
    // 磁場以外の力を半分ずつ回転の前後に分けるため、他の外力をすべて蓄積した後に呼びます。
    // 一様重力はForceへ蓄積されず積分時に加わるので、加速度として受け取ります。
    // 減衰と接触はこの後に解決されるため、回転の計算には含まれません。
    void ApplyBorisMagneticForces(Scene& scene, const math::Vec3& gravity, float fixedDeltaTime) const;

    // Scene内の点電荷相互作用を選択中のCoulomb Solverで評価し、RigidBodyComponent::Forceへ蓄積します。
    void ApplyCoulombForces(Scene& scene);
};

} // namespace Raven::ph
