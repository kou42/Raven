#include "Raven/Physics/ConservationObservationController.h"

#include "Raven/Scene/Scene.h"

#include <utility>

namespace Raven::ph
{
bool WorldObservationInterval::MatchesAfter(const conservation::ConservationObservationStamp& stamp) const
{
    return m_Status == WorldObservationStatus::Observed && m_After.has_value()
        && m_After->m_Snapshot.GetStamp().Matches(stamp);
}

ConservationObservationController::ConservationObservationController(EntityHandle target, std::uint64_t runId,
    std::uint64_t epoch, conservation::ConservationVector3 origin)
    : m_Target(target), m_RunId(runId), m_Epoch(epoch), m_Origin(origin)
{
    // 登録時に確保する。固定Step中は履歴を上書きし、入力やSceneの参照を保持しない。
    m_History.reserve(HistoryCapacity);
}

bool ConservationObservationController::IsTargetAlive(const Scene& scene) const
{
    return scene.IsEntityAlive(m_Target);
}

std::uint64_t ConservationObservationController::GetEpoch() const
{
    return m_Epoch;
}

void ConservationObservationController::RejectInput(WorldObservationReason reason)
{
    WorldObservationInterval interval;
    interval.m_Status = WorldObservationStatus::InputRejected;
    interval.m_Reason = reason;
    Publish(std::move(interval));
}

RigidBodyObservation ConservationObservationController::Sample(Scene& scene, std::uint64_t tick,
    double seconds, conservation::ObservationPhase phase)
{
    conservation::ConservationObservationStamp stamp;
    stamp.m_Context.m_Scope = {m_RunId, m_Target.Value(), conservation::ConservationBoundary::Open};
    // 選択した単一剛体の外部交換は未計測。閉鎖系と推定せず、共通のworld慣性系を使う。
    stamp.m_Context.m_FrameId = m_RunId;
    stamp.m_Context.m_AngularMomentumOrigin = m_Origin;
    stamp.m_Context.m_Tick = tick;
    stamp.m_Context.m_TimeSeconds = seconds;
    stamp.m_RunId = m_RunId;
    stamp.m_Epoch = m_Epoch;
    stamp.m_StateGeneration = tick;
    stamp.m_Phase = phase;
    ++m_Statistics.m_Samples;
    return ObserveRigidBody(scene, Entity(m_Target, &scene), stamp, m_Epoch, m_Collector);
}

void ConservationObservationController::Begin(Scene& scene, std::uint64_t tick, double seconds)
{
    if (m_Pending.has_value())
    {
        // 再入時に異なるStepの端点を結合しない。
        m_Pending->m_Reason = WorldObservationReason::InterruptedStep;
        Publish(std::move(*m_Pending));
    }
    m_Pending.emplace();
    m_Pending->m_Before = Sample(scene, tick, seconds, conservation::ObservationPhase::Before);
}

void ConservationObservationController::Finish(Scene& scene, std::uint64_t tick, double seconds,
    bool isTransformValid, bool isRigidOnly)
{
    if (m_Pending.has_value() == false)
    {
        return;
    }
    auto& interval = *m_Pending;
    if (isTransformValid == false)
    {
        // 途中まで適用された状態を巻き戻したとは扱わず、未確定の姿勢からAfterを作らない。
        interval.m_Reason = WorldObservationReason::OutputTransform;
    }
    else
    {
        interval.m_After = Sample(scene, tick, seconds, conservation::ObservationPhase::After);
        if (interval.m_Before->m_Error != RigidBodyObservationError::None
            || interval.m_After->m_Error != RigidBodyObservationError::None)
        {
            interval.m_Reason = WorldObservationReason::TargetObservation;
        }
        else if (isRigidOnly == false)
        {
            interval.m_Reason = WorldObservationReason::UnconfirmedDomain;
        }
        else
        {
            interval.m_Status = WorldObservationStatus::Observed;
        }
    }
    Publish(std::move(interval));
    m_Pending.reset();
}

void ConservationObservationController::Publish(WorldObservationInterval interval)
{
    if (m_History.size() < HistoryCapacity)
    {
        m_History.push_back(std::move(interval));
        ++m_Statistics.m_Count;
    }
    else
    {
        m_History[m_Next] = std::move(interval);
        ++m_Statistics.m_Discarded;
    }
    m_Next = (m_Next + 1) % HistoryCapacity;
}

std::optional<WorldObservationInterval> ConservationObservationController::GetInterval(std::size_t age) const
{
    if (age >= m_History.size())
    {
        return std::nullopt;
    }
    const auto index = (m_Next + HistoryCapacity - 1 - age) % HistoryCapacity;
    return m_History[index];
}

WorldObservationStatistics ConservationObservationController::GetStatistics() const
{
    return m_Statistics;
}
}
