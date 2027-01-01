#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "Raven/Physics/Coupling/FluidRigidBodyWorldCoupling.h"
#include "Raven/Physics/Coupling/RigidThermalContact.h"
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"

namespace Raven::ph
{
class FluidSimulationParticipant;

enum class SimulationStepResult
{
    Completed,

    // 以下は何も変更していません。
    InvalidTimeStep, // dtが正の有限値ではないか、時刻が進まない大きさです。
    Reentrant,       // Step中に、流体の参加者などから呼ばれました。
    Faulted,         // 以前のStepが途中で失敗しています。ClearFault()まで進めません。
    RigidBodyFailed, // 剛体の計算が非有限値になりました。剛体も呼ぶ前のままです。

    // 以下は途中まで変更しています。時刻は進めず、ClearFault()まで次のStepを拒否します。
    FluidFailed,         // 流体の計算後の粒子に、非有限値があります。FluidCouplingBindingのある流体だけを調べます。
    CouplingFailed,      // 流体と剛体の交換を、両側へ適用できませんでした。
    ThermalFailed,       // 熱の計算後の温度か液相率が非有限値です。
    UnexpectedRigidStep  // 流体の参加者が、このWorldの剛体を別に進めました。
};

struct SimulationAdvanceResult
{
    SimulationStepResult Result = SimulationStepResult::Completed;
    std::uint32_t CompletedSteps = 0;
    // 上限に達したため進めなかった時間です。次の呼び出しへは持ち越しません。
    double DroppedSeconds = 0.0;
};

// 最後に完了したStepの値です。
struct SimulationStepStatistics
{
    FluidStaticColliderCouplingStatistics FluidStatic{};
    FluidRigidBodyCouplingStatistics FluidRigidBody{};
    std::size_t RigidThermalContactCount = 0;
};

// ============================================================================
// SimulationWorld
// ============================================================================
// SceneやEntityを使わずに、剛体、流体、熱とその連成を、同じ固定Stepで1回ずつ進めます。
//
// 1 Stepの順序はSceneのPhysicsSimulationWorldと同じです。
//   1. 剛体（AddForce()で加えた外力を含む）
//   2. 登録順にすべての流体
//   3. 流体ごとに、Staticの剛体、Dynamicの剛体との交換。剛体の速度だけが変わり、位置は次のStepで動きます
//   4. 1で検出した剛体の接触を熱接触へ変え、熱を進める
//
// 対応する連成は、流体と剛体（FluidRigidBodyWorldCoupling）、剛体の接触による熱伝導の2つだけです。
// 重力以外の外力（電磁気、天体の引力）は、Stepの前にGetRigidBodyWorld()へ加えてください。
// 柔体、連続体、格子の流体と熱は含みません。
//
// 共通の約束:
//   - 変更する関数は、無効な入力とStep中の呼び出しに対してfalseを返し、何も変更しません。
//   - 1つのWorldを複数のThreadから同時に使えません。
//   - 保存と復元には対応しません。
class SimulationWorld
{
public:
    SimulationWorld() = default;
    SimulationWorld(const SimulationWorld&) = delete;
    SimulationWorld& operator=(const SimulationWorld&) = delete;

    // 剛体と熱の登録に使います。Step()とClear()は直接呼ばないでください。時刻がこのWorldとずれます。
    RigidBodyWorld& GetRigidBodyWorld() { return m_RigidBodyWorld; }
    const RigidBodyWorld& GetRigidBodyWorld() const { return m_RigidBodyWorld; }
    ThermalWorld& GetThermalWorld() { return m_ThermalWorld; }
    const ThermalWorld& GetThermalWorld() const { return m_ThermalWorld; }

    // ------------------------------------------------------------------------
    // 流体
    // ------------------------------------------------------------------------
    // 参加者を非所有で参照します。参加者が返すFluidCouplingBindingも、登録を外すまで同じ場所に残してください。
    // 設定の変更は次のStepから使います。登録済みの参加者と、登録済みの流体と同じ粒子配列は拒否します。
    bool RegisterFluid(FluidSimulationParticipant& participant);
    bool UnregisterFluid(FluidSimulationParticipant& participant);
    std::size_t GetFluidCount() const { return m_Fluids.size(); }

    // 流体と剛体の交換を1 Stepごとに記録します。非所有なので、破棄前にnullptrを設定してください。
    // 途中で失敗したStepの記録は未完了のまま残り、台帳へ移せません。
    bool SetFluidExchangeLog(FluidRigidBodyExchangeLog* pLog);

    // ------------------------------------------------------------------------
    // 剛体の接触による熱伝導
    // ------------------------------------------------------------------------
    // 剛体と、GetThermalWorld()へ登録済みの物体を対応付けます。両方に対応がある組だけが、触れている間に熱を
    // やり取りします。thermalBodyは非所有です。1つの剛体に対応は1つで、再設定すると置き換えます。
    // 剛体を破棄するか熱の登録を外すと、次のStepで対応も外れます。thermalBodyを破棄するときは、先に
    // RemoveRigidThermalBody()とUnregisterBody()を呼んでください。同じアドレスの別の物体とは区別できません。
    bool SetRigidThermalBody(RigidBodyId id, ThermalBody& thermalBody, const RigidThermalContactSettings& settings = {});
    bool RemoveRigidThermalBody(RigidBodyId id);
    std::size_t GetRigidThermalBodyCount() const { return m_ThermalLinks.size(); }

    // ------------------------------------------------------------------------
    // 時間の更新
    // ------------------------------------------------------------------------
    // 1 Step進めます。参加者やメモリ確保が例外を投げた場合は、その例外を伝えます。剛体を進めた後の例外では、
    // 途中で失敗した場合と同じくClearFault()が必要です。
    SimulationStepResult Step(float fixedDeltaTime);

    // 経過時間をためて、固定Stepを0回以上進めます。上限まで進めても残る整数Step分の時間は破棄し、端数は残します。
    // Stepが失敗した場合はそこで止め、失敗したStepの時間は残します。elapsedSecondsは0以上の有限値です。
    SimulationAdvanceResult Advance(float elapsedSeconds, float fixedDeltaTime, std::uint32_t maximumSteps);

    // 描画などの外部出力を更新します。Advance()の後に1回呼ぶと、途中の状態を出力しません。
    void SynchronizeOutputs();

    bool IsFaulted() const { return m_IsFaulted; }
    // 途中まで変わった状態は戻しません。粒子、剛体、温度を利用側で正しい値へ直してから呼んでください。
    bool ClearFault();

    // 完了したStepだけを数えます。
    std::uint64_t GetTick() const { return m_Tick; }
    double GetSimulatedTime() const { return m_SimulatedTime; }
    const SimulationStepStatistics& GetLastStatistics() const { return m_LastStatistics; }

private:
    struct FluidEntry
    {
        FluidSimulationParticipant* m_pParticipant = nullptr;
        FluidCouplingBinding* m_pBinding = nullptr;
    };

    struct ThermalLink
    {
        RigidBodyId m_Id{};
        ThermalBody* m_pBody = nullptr;
        RigidThermalContactSettings m_Settings{};
    };

    SimulationStepResult StepDomains(float fixedDeltaTime, SimulationStepStatistics& statistics);
    bool StepThermal(float fixedDeltaTime, SimulationStepStatistics& statistics);
    std::vector<ThermalLink>::iterator FindLinkPosition(std::uint32_t bodyIndex);
    const ThermalLink* FindLink(RigidBodyId id);

private:
    RigidBodyWorld m_RigidBodyWorld;
    ThermalWorld m_ThermalWorld;
    FluidRigidBodyWorldCoupling m_FluidCoupling;
    std::vector<FluidEntry> m_Fluids;
    std::vector<ThermalLink> m_ThermalLinks; // 剛体の番号の順。
    FluidRigidBodyExchangeLog* m_pFluidLog = nullptr;

    bool m_IsStepping = false;
    bool m_IsFaulted = false;
    std::uint64_t m_Tick = 0;
    double m_SimulatedTime = 0.0;
    double m_PendingSeconds = 0.0;
    SimulationStepStatistics m_LastStatistics{};
};

} // namespace Raven::ph
