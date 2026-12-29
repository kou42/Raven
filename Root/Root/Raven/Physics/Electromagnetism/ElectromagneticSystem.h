#pragma once

#include <cstddef>
#include <vector>

#include "Raven/Physics/Electromagnetism/BarnesHutCoulombSolver.h"
#include "Raven/Physics/Electromagnetism/CoulombForce.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticStatistics.h"
#include "Raven/Physics/Electromagnetism/ElectricField.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"

namespace Raven
{
class Scene;
}

namespace Raven::ph
{

enum class CoulombSolverMode
{
    Automatic,
    Direct,
    BarnesHut
};

// 磁気力を速度へ反映する方法です。
enum class MagneticForceMode
{
    // ステップ開始時の速度から F = q(v x B) を求めます。磁場だけでも速さが毎ステップ増えます。
    StepStartVelocity,
    // Boris法で速度を回転させ、その変化と等価な力を加えます。磁場だけでは速さが変わりません。
    Boris
};

struct CoulombSolverSelectionSettings
{
    CoulombSolverMode Mode = CoulombSolverMode::Automatic;
    std::size_t BarnesHutBodyThreshold = 15000u;
    std::size_t DirectBodyThreshold = 12500u;
    double BarnesHutTheta = 0.25;
};

class ElectromagneticSystem
{
public:
    // 外部ElectricFieldはSystemが所有しません。Scene/Demo等でFieldの寿命を管理し、
    // 登録解除はField破棄前に行います。同一Fieldの二重登録は拒否します。
    bool RegisterElectricField(const ElectricField& electricField);
    bool UnregisterElectricField(const ElectricField& electricField);
    void ClearElectricFields();

    bool ContainsElectricField(const ElectricField& electricField) const;
    std::size_t GetRegisteredElectricFieldCount() const { return m_ElectricFields.size(); }
    const std::vector<const ElectricField*>& GetRegisteredElectricFields() const { return m_ElectricFields; }

    // MagneticFieldもElectricFieldと同じ非所有Lifetime契約で保持します。
    bool RegisterMagneticField(const MagneticField& magneticField);
    bool UnregisterMagneticField(const MagneticField& magneticField);
    void ClearMagneticFields();

    bool ContainsMagneticField(const MagneticField& magneticField) const;
    std::size_t GetRegisteredMagneticFieldCount() const { return m_MagneticFields.size(); }
    const std::vector<const MagneticField*>& GetRegisteredMagneticFields() const
    {
        return m_MagneticFields;
    }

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

    // 初期値はStepStartVelocityで、既存の計算結果を変えません。
    void SetMagneticForceMode(MagneticForceMode mode) { m_MagneticForceMode = mode; }
    MagneticForceMode GetMagneticForceMode() const { return m_MagneticForceMode; }

    // Scene内の点電荷相互作用を選択中のCoulomb Solverで評価し、RigidBodyComponent::Forceへ蓄積します。
    // Automaticではbody数にhysteresisを持たせ、閾値付近でDirect/Barnes-Hutが毎step反転することを防ぎます。
    void ApplyCoulombForces(Scene& scene);

    void SetCoulombSolverSelectionSettings(const CoulombSolverSelectionSettings& settings);
    const CoulombSolverSelectionSettings& GetCoulombSolverSelectionSettings() const
    {
        return m_CoulombSolverSelectionSettings;
    }

    const ElectromagneticStatistics& GetStatistics() const { return m_Statistics; }

    void SetCoulombForceSettings(const CoulombForceSettings& settings)
    {
        m_CoulombForceSettings = settings;
    }

    const CoulombForceSettings& GetCoulombForceSettings() const
    {
        return m_CoulombForceSettings;
    }

private:
    // 巻き戻しのために、Stepを跨いで持ち越すm_AutomaticUsingBarnesHutを保存・復元します。
    friend class PhysicsWorldState;

    bool ShouldUseBarnesHut(std::size_t bodyCount);
    // 登録済み磁場を重ね合わせた磁束密度を返します。
    math::Vec3 EvaluateMagneticField(const math::Vec3& worldPosition) const;

    std::vector<const ElectricField*> m_ElectricFields;
    std::vector<const MagneticField*> m_MagneticFields;
    MagneticForceMode m_MagneticForceMode = MagneticForceMode::StepStartVelocity;
    CoulombForceSettings m_CoulombForceSettings{};
    CoulombSolverSelectionSettings m_CoulombSolverSelectionSettings{};
    BarnesHutCoulombSolver m_BarnesHutCoulombSolver{};
    bool m_AutomaticUsingBarnesHut = false;
    ElectromagneticStatistics m_Statistics{};
};

} // namespace Raven::ph
