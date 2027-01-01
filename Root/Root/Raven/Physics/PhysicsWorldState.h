#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"

namespace Raven::ph
{

// 剛体物理が固定ステップを跨いで保持する状態の写しです。SceneSnapshotが所有します。
//
// 含む: 重力（変更後の起床の予約を含む）、BroadPhase（衝突除外の登録を含む）、接触、関節、重心モードの登録、物理の時刻、
//       天体の重力のCache、クーロン力の計算方法の切り替え、格子の熱、連続体の変位と速度。
// 電場・磁場・温度場は外部が所有するため、登録が同じことだけを確認し、場の設定値は戻しません。
// 含まない: Componentの値と重心モードの実行時状態（SceneSnapshotが扱う）、Solverの設定、診断用の統計。
// 前回の接触も含みません。次のStepの衝突検出が、読み取る前に今回の接触で必ず上書きするためです。
// Solverの設定は調整用の値のため、復元で調整中の値を過去へ戻さないように対象外とします。
class PhysicsWorldState final
{
public:
    // 同じ写しへ繰り返し保存すると、確保済みの容量を再利用します。例外が発生した場合の内容は不定です。
    void CopyFrom(const PhysicsSimulationWorld& world);

    // Worldの状態と写しを、例外を出さずに交換します。柔体と熱の登録は空にします。
    // FindChangedRegistration()がnullptrを返す場合だけ呼んでください。
    void SwapWith(PhysicsSimulationWorld& world) noexcept;

    // 確保済みの領域の概算byte数です。
    std::size_t GetAllocatedBytes() const;

    // 保存に対応していない機能が登録されている場合、その名前を返します。なければnullptrです。
    // 流体は、粒子の持ち主がSceneへ登録されているか確認する必要があるため、SceneSnapshotが判定します。
    // 一部の領域だけを過去へ戻すと、時刻の異なる状態どうしが力をやり取りするためです。
    static const char* FindUnsupportedFeature(const PhysicsSimulationWorld& world);

    // 保存後に場や連続体の登録が変わり、値の一部しか戻せない場合、その機能の名前を返します。なければnullptrです。
    const char* FindChangedRegistration(const PhysicsSimulationWorld& world) const;

private:
    struct ContinuumRecord
    {
        // 登録の比較に使います。同じアドレスへ作られた別の参加者は、StateのPreparationIdで区別します。
        continuum::ContinuumDynamicsParticipant* pParticipant = nullptr;
        continuum::ContinuumDynamicsParticipant::RuntimeState State;
    };

    UniformGravityField m_GravityField{};
    bool m_ShouldWakeAllBodies = false;
    BroadPhase m_BroadPhase;
    std::vector<ContactManifold> m_Manifolds;
    std::vector<JointVelocityConstraint> m_JointVelocityConstraints;
    std::vector<PhysicsWorld::CenterOfMassEnrollment> m_CenterOfMassBodies;
    AstroWorld::RuntimeState m_AstroState;
    bool m_IsCoulombUsingBarnesHut = false;
    std::vector<const ElectricField*> m_ElectricFields;
    std::vector<const MagneticField*> m_MagneticFields;
    std::vector<CelestialDipoleMagneticFieldBinding> m_DipoleBindings;
    std::vector<TemperatureField*> m_TemperatureFields;
    // 参照を保持して、破棄後に同じアドレスへ作られた別のCouplingと取り違えることを防ぎます。
    std::shared_ptr<GridThermalCoupling> m_GridThermalCoupling;
    GridThermalCoupling::RuntimeState m_GridThermalState;
    std::vector<ContinuumRecord> m_ContinuumRecords;
    std::uint64_t m_SimulationTick = 0;
    double m_SimulationTimeSeconds = 0.0;
};

}
