#pragma once

#include "Raven/Physics/RigidBodyConservation.h"

#include <vector>

namespace Raven::ph
{
enum class WorldObservationStatus { Observed, InputRejected, Partial };
enum class WorldObservationReason
{
    None,
    InvalidDeltaTime,
    InputTransform,
    OutputTransform,
    TargetObservation,
    UnconfirmedDomain,
    InterruptedStep
};

struct WorldObservationInterval
{
    // Observedは選択した剛体の両端が採取済みという意味。全Domainの完了や収支の合格は表さない。
    WorldObservationStatus m_Status = WorldObservationStatus::Partial;
    WorldObservationReason m_Reason = WorldObservationReason::None;
    std::optional<RigidBodyObservation> m_Before;
    std::optional<RigidBodyObservation> m_After;

    // 遅延した結果は同一の観測点に対応する場合に限り照合できる。外部Domainの値は取り込まない。
    bool MatchesAfter(const conservation::ConservationObservationStamp& stamp) const;
};

struct WorldObservationStatistics
{
    std::size_t m_Count = 0;
    std::uint64_t m_Discarded = 0;
    std::uint64_t m_Samples = 0;
};

class ConservationObservationController
{
public:
    static constexpr std::size_t HistoryCapacity = 8;

    ConservationObservationController(EntityHandle target, std::uint64_t runId, std::uint64_t epoch,
        conservation::ConservationVector3 origin);
    bool IsTargetAlive(const Scene& scene) const;
    std::uint64_t GetEpoch() const;
    void RejectInput(WorldObservationReason reason);
    void Begin(Scene& scene, std::uint64_t tick, double seconds);
    void Finish(Scene& scene, std::uint64_t tick, double seconds, bool isTransformValid, bool isRigidOnly);
    std::optional<WorldObservationInterval> GetInterval(std::size_t age) const;
    WorldObservationStatistics GetStatistics() const;

private:
    RigidBodyObservation Sample(Scene& scene, std::uint64_t tick, double seconds,
        conservation::ObservationPhase phase);
    void Publish(WorldObservationInterval interval);

    EntityHandle m_Target;
    std::uint64_t m_RunId;
    std::uint64_t m_Epoch;
    conservation::ConservationVector3 m_Origin;
    conservation::ConservationCollector m_Collector{4};
    std::vector<WorldObservationInterval> m_History;
    std::size_t m_Next = 0;
    std::optional<WorldObservationInterval> m_Pending;
    WorldObservationStatistics m_Statistics;
};
}
