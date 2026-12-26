#pragma once

#include "Raven/Math/MathMatrix.h"
#include "Raven/Physics/Conservation/Balance/ConservationLedger.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Scene/Entity.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace Raven
{
class Scene;
}

namespace Raven::ph
{
struct RigidBodyVelocitySample
{
    math::Vec3 m_Linear{};
    math::Vec3 m_Angular{};
};

// 力積の適用直前と直後に読んだ剛体の状態。適用側の成否は、予定量ではなくこの差から判断する。
struct RigidBodyImpulseSample
{
    EntityHandle m_Entity{};
    bool m_HasBody = false; // 適用時に剛体が存在しなければfalse。受け取った量はゼロで確定する。
    float m_InverseMass = 0.0f;
    math::Mat3 m_InverseInertia{};
    math::Vec3 m_Center{};
    RigidBodyVelocitySample m_Before;
    RigidBodyVelocitySample m_After;
};

RigidBodyImpulseSample BeginRigidBodyImpulse(const Scene& scene, EntityHandle entity);
void EndRigidBodyImpulse(const Scene& scene, RigidBodyImpulseSample& sample);

enum class FluidExchangeKind { PositionCorrection, Normal, Pressure, Buoyancy, Drag, StaticCollider };

struct FluidParticleMotion
{
    math::Vec3 m_Position{};
    math::Vec3 m_Velocity{};
};

struct FluidExchangeSample
{
    FluidExchangeKind m_Kind = FluidExchangeKind::Normal;
    // 所有する配列の判別だけに使い、参照しない。配列を再確保する前に台帳へ移す。
    const FluidParticle* m_pParticle = nullptr;
    float m_ParticleMass = 0.0f;
    FluidParticleMotion m_Before;
    FluidParticleMotion m_After;
    RigidBodyImpulseSample m_Rigid; // StaticColliderではm_Entityだけを使う。
    math::Vec3 m_IntendedOnRigid{}; // 参考値。合計には使わない。
};

// 直近の1 fixed stepで適用された交換の記録。容量は構築時に確保し、超えた分は件数だけを残す。
// 記録する側は非所有で参照するため、設定を外すまで破棄しない。
template <typename TSample>
class ExchangeStepLog
{
public:
    explicit ExchangeStepLog(std::size_t capacity) : m_Capacity(capacity)
    {
        m_Samples.reserve(capacity);
    }

    void BeginStep()
    {
        m_Samples.clear();
        m_Dropped = 0;
        m_IsComplete = false;
        ++m_Step;
    }

    void Record(const TSample& sample)
    {
        if (m_Samples.size() >= m_Capacity)
        {
            ++m_Dropped;
            return;
        }
        m_Samples.push_back(sample);
    }

    void CompleteStep()
    {
        m_IsComplete = true;
    }

    std::span<const TSample> GetSamples() const
    {
        return m_Samples;
    }

    std::size_t GetDroppedCount() const
    {
        return m_Dropped;
    }

    // 1から始まる番号。複数stepを連続実行した場合の読み落としを判別できる。
    std::uint64_t GetStep() const
    {
        return m_Step;
    }

    bool IsComplete() const
    {
        return m_IsComplete;
    }

private:
    std::vector<TSample> m_Samples;
    std::size_t m_Capacity;
    std::size_t m_Dropped = 0;
    std::uint64_t m_Step = 0;
    bool m_IsComplete = false;
};

class FluidRigidBodyExchangeLog : public ExchangeStepLog<FluidExchangeSample>
{
public:
    using ExchangeStepLog::ExchangeStepLog;
};

// 台帳の開始済み区間へ記録するときの共通情報。
struct ExchangeTarget
{
    conservation::ConservationLedger& m_Ledger;
    const conservation::LedgerInterval& m_Interval;
    std::uint64_t m_ProducerId = 0;
    std::uint64_t m_ExpectedStep = 0; // 観測対象のstep番号。producerの世代としても使う。
    std::uint64_t m_ReservoirId = 0; // 選択していない相手を系の外側として記録するときのID。
};

struct RigidBodyExchangeOwner
{
    EntityHandle m_Entity{};
    std::uint64_t m_OwnerId = 0;
};

// 台帳の所有者は世代0を未設定とみなすが、Entityの世代は0から始まる。1を加えて区別する。
std::uint64_t GetExchangeOwnerGeneration(EntityHandle entity);

enum class ExchangeReportError { None, IncompleteStep, StaleStep, CapacityExceeded, StaleOwner, LedgerRejected };

struct ExchangeReport
{
    ExchangeReportError m_Error = ExchangeReportError::None;
    std::size_t m_Records = 0;
    // 失敗時は完了substepを0とし、台帳に欠落のある区間を評価させない。
    conservation::ProducerCompletion m_Completion;
};

// 記録に欠落がなく、対象のstepと一致することを確認する。問題があればm_Errorへ設定する。
template <typename TSample>
ExchangeReport BeginExchangeReport(const ExchangeStepLog<TSample>& log, const ExchangeTarget& target)
{
    ExchangeReport report;
    report.m_Completion = {target.m_ProducerId, target.m_ExpectedStep, 0};
    if (log.IsComplete() == false)
    {
        report.m_Error = ExchangeReportError::IncompleteStep;
    }
    else if (log.GetStep() != target.m_ExpectedStep)
    {
        report.m_Error = ExchangeReportError::StaleStep;
    }
    else if (log.GetDroppedCount() != 0)
    {
        report.m_Error = ExchangeReportError::CapacityExceeded;
    }
    return report;
}

struct FluidExchangeOwner
{
    std::span<const FluidParticle> m_Particles;
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
};

inline constexpr std::uint64_t MomentumExchangeDefinition = 1;

// 両側の運動量と角運動量を、それぞれの状態変化から求めて記録する。片側の値から反対側を作らない。
// どちらも選択していない交換は記録しない。
ExchangeReport RecordFluidRigidBodyExchange(const FluidRigidBodyExchangeLog& log,
    std::span<const FluidExchangeOwner> fluids, std::span<const RigidBodyExchangeOwner> rigids,
    const ExchangeTarget& target);

// 以下は剛体を相手とする他のCouplingと共有する。
struct MomentumEndpoint
{
    conservation::EndpointKind m_Kind = conservation::EndpointKind::Reservoir;
    std::uint64_t m_Id = 0;
    std::uint64_t m_Generation = 0;
    conservation::EndpointStatus m_Status = conservation::EndpointStatus::Missing;
    conservation::ConservationVector3 m_Linear;
    // 慣性を復元できない剛体では、線運動量だけが判明する。
    std::optional<conservation::ConservationVector3> m_Angular;
    std::optional<conservation::ConservationVector3> m_IntendedLinear;
};

struct RigidBodyOwnerMatch
{
    const RigidBodyExchangeOwner* m_pOwner = nullptr;
    bool m_IsStale = false; // 同じ番号の別世代を選択している。
};

RigidBodyOwnerMatch FindRigidBodyOwner(std::span<const RigidBodyExchangeOwner> owners, EntityHandle entity);
MomentumEndpoint MeasureRigidBodyImpulse(const RigidBodyImpulseSample& sample,
    conservation::ConservationVector3 origin, const RigidBodyExchangeOwner* pOwner, std::uint64_t reservoirId,
    std::optional<conservation::ConservationVector3> intended);
conservation::LedgerError RecordMomentumExchange(const ExchangeTarget& target, std::uint64_t sequence,
    const MomentumEndpoint& first, const MomentumEndpoint& second);
}
