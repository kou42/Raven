#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "Raven/Physics/Electromagnetism/BarnesHutCoulombSolver.h"
#include "Raven/Physics/Electromagnetism/CoulombForce.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticStatistics.h"
#include "Raven/Physics/Electromagnetism/ElectricField.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"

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

// 点電荷として扱う物体の、計算時点の状態です。単位はm、m/s、C、1/kgです。
struct ChargedBodyState
{
    math::Vec3 Position{};
    math::Vec3 Velocity{};
    double ChargeCoulombs = 0.0;
    float InverseMass = 0.0f; // Boris法だけが使います。0以下の物体は動かないものとして扱います。
};

// ============================================================================
// ElectromagneticWorld
// ============================================================================
// 荷電物体の状態から、電場、磁場、Coulomb相互作用の力[N]を計算します。
// 物体を所有せず、力の適用と積分は呼び出し側が行います。Sceneの剛体へ適用する場合は、
// 派生したElectromagneticSystemを使います。位置と力はfloat、Coulomb相互作用の計算はdoubleです。
// 1つのWorldを複数threadから同時に操作できません。
class ElectromagneticWorld
{
public:
    // 外部ElectricFieldはWorldが所有しません。Scene/Demo等でFieldの寿命を管理し、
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

    // 登録済みの電場を重ね合わせ、F=qEを返します。
    math::Vec3 ComputeElectricFieldForce(const ChargedBodyState& body) const;

    // 登録済みの磁場を重ね合わせた磁束密度[T]を返します。
    math::Vec3 EvaluateMagneticField(const math::Vec3& worldPosition) const;
    // 登録済みの磁場を重ね合わせ、F=q(v x B)を返します。速度は与えた時点の値を使います。
    math::Vec3 ComputeMagneticFieldForce(const ChargedBodyState& body) const;

    // Boris法による速度変化と等価な力を求めます。magneticFieldにはEvaluateMagneticField()の値を渡します。
    // v += F / m * dt で積分すると、磁場だけでは速さが変わりません。
    // accelerationは磁場以外の力による加速度です。その半分ずつを回転の前後に分けるため、すべて合計した値を渡します。
    // dtまたは逆質量が0以下の場合と、結果が非有限の場合はfalseを返し、outForceを変えません。
    static bool TryComputeBorisForce(const ChargedBodyState& body, const math::Vec3& magneticField,
        const math::Vec3& acceleration, float fixedDeltaTime, math::Vec3& outForce);

    // 物体同士のCoulomb相互作用を選択中のSolverで計算し、bodiesと同じ順に返します。
    // Automaticではbody数にhysteresisを持たせ、閾値付近でDirect/Barnes-Hutが毎step反転することを防ぎます。
    // 位置か電荷が非有限の場合はfalseを返してoutForcesを空にし、Solverの選択と統計を変えません。
    bool ComputeCoulombForces(std::span<const ChargedBodyState> bodies, std::vector<math::Vec3>& outForces);

    // 初期値はStepStartVelocityで、既存の計算結果を変えません。
    void SetMagneticForceMode(MagneticForceMode mode) { m_MagneticForceMode = mode; }
    MagneticForceMode GetMagneticForceMode() const { return m_MagneticForceMode; }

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

protected:
    // 入力を検査せずに計算します。ElectromagneticSystemは、非有限の力を剛体ごとに除く従来の動作を保つために使います。
    void ComputeCollectedCoulombForces(std::span<const ChargedBodyState> bodies, std::vector<math::Vec3>& outForces);
    ElectromagneticStatistics& GetMutableStatistics() { return m_Statistics; }

private:
    // 巻き戻しのために、Stepを跨いで持ち越すm_AutomaticUsingBarnesHutを保存・復元します。
    friend class PhysicsWorldState;

    bool ShouldUseBarnesHut(std::size_t bodyCount);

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
