#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Raven/Physics/PhysicsSimulationWorld.h"

namespace Raven::ph
{

// 剛体物理が固定ステップを跨いで保持する状態の写しです。SceneSnapshotが所有します。
//
// 含む: 重力、BroadPhase（衝突除外の登録を含む）、接触、関節、重心モードの登録、物理の時刻。
// 含まない: Componentの値と重心モードの実行時状態（SceneSnapshotが扱う）、Solverの設定、診断用の統計。
// 前回の接触も含みません。次のStepの衝突検出が、読み取る前に今回の接触で必ず上書きするためです。
// Solverの設定は調整用の値のため、復元で調整中の値を過去へ戻さないように対象外とします。
class PhysicsWorldState final
{
public:
    // 同じ写しへ繰り返し保存すると、確保済みの容量を再利用します。例外が発生した場合の内容は不定です。
    void CopyFrom(const PhysicsSimulationWorld& world);

    // Worldの状態と写しを、例外を出さずに交換します。柔体の登録は空にします。
    void SwapWith(PhysicsSimulationWorld& world) noexcept;

    // 確保済みの領域の概算byte数です。
    std::size_t GetAllocatedBytes() const;

    // 保存に対応していない機能が登録されている場合、その名前を返します。なければnullptrです。
    // 流体は、粒子の持ち主がSceneへ登録されているか確認する必要があるため、SceneSnapshotが判定します。
    // 一部の領域だけを過去へ戻すと、時刻の異なる状態どうしが力をやり取りするためです。
    static const char* FindUnsupportedFeature(const PhysicsSimulationWorld& world);

private:
    UniformGravityField m_GravityField{};
    BroadPhase m_BroadPhase;
    std::vector<ContactManifold> m_Manifolds;
    std::vector<JointVelocityConstraint> m_JointVelocityConstraints;
    std::vector<PhysicsWorld::CenterOfMassEnrollment> m_CenterOfMassBodies;
    std::uint64_t m_SimulationTick = 0;
    double m_SimulationTimeSeconds = 0.0;
};

}
