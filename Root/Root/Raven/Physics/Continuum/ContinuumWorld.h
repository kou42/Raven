#pragma once

#include "Raven/Physics/Continuum/ContinuumDynamicsParticipant.h"

#include <cstddef>
#include <vector>

// Physics Subsystem Integration PSI09: 線形動的 FEM の参加者の登録と、固定ステップ・出力同期の呼び出しです。
//
// 参加者は呼出側が所有します。World と参加者のどちらが先に破棄されても登録が外れるため、破棄済みの参照は残りません。
// 1 つの参加者を登録できる World は 1 つだけです。
namespace Raven::ph::continuum
{
class ContinuumWorld
{
public:
    ContinuumWorld() = default;
    ~ContinuumWorld();
    ContinuumWorld(const ContinuumWorld&) = delete;
    ContinuumWorld& operator=(const ContinuumWorld&) = delete;

    // 登録済みの参加者は、別の World に登録されている場合も含めて false です。
    bool RegisterParticipant(ContinuumDynamicsParticipant& participant);
    bool UnregisterParticipant(ContinuumDynamicsParticipant& participant);
    void Clear();
    [[nodiscard]] std::size_t GetParticipantCount() const;
    [[nodiscard]] const std::vector<ContinuumDynamicsParticipant*>& GetParticipants() const { return m_Participants; }

    // 登録順に 1 ステップ進めます。ある参加者が拒否しても、残りの参加者は進めます。
    void StepSimulation(const ContinuumStepInput& input);
    void SynchronizeOutputs();

private:
    std::vector<ContinuumDynamicsParticipant*> m_Participants;
};
}
