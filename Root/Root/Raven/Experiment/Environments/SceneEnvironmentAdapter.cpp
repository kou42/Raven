#include "Raven/Experiment/Environments/SceneEnvironmentAdapter.h"

#include "Raven/Scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Raven::experiment
{
class SceneEnvironmentAdapter::FrameControl final : public Scene::FixedStepControl
{
public:
    FrameControl(SceneEnvironmentAdapter& adapter, std::span<const Action> actions, SceneExperimentFrame& frame)
        : m_Adapter(adapter), m_Actions(actions), m_Frame(frame)
    {
    }

    bool BeforeStep() override
    {
        if (m_Adapter.IsCurrent() == false)
        {
            Fail(ExperimentStatus::StaleResult);
        }
        if (m_Adapter.m_IsActive == false || m_Frame.m_ConsumedActions == m_Actions.size())
        {
            return false;
        }

        const auto& action = m_Actions[m_Frame.m_ConsumedActions];
        m_Frame.m_Status = action.Validate(m_Adapter.m_Task.GetSchema());
        if (m_Frame.m_Status != ExperimentStatus::Success)
        {
            return false;
        }

        m_Step.m_RequestedAction = action;
        m_Step.m_AppliedAction = action;
        m_Frame.m_Status = m_Adapter.m_Task.ApplyAction(m_Adapter.m_Scene, action);
        if (m_Frame.m_Status != ExperimentStatus::Success)
        {
            return false;
        }
        // この先の物理・観測で失敗しても、適用済みのactionは再送させない。
        ++m_Frame.m_ConsumedActions;
        return true;
    }

    void AfterStep(bool didAdvance) override
    {
        if (didAdvance == false)
        {
            Fail(ExperimentStatus::NumericalFailure);
            return;
        }

        ++m_Adapter.m_WorldTick;
        m_Step.m_Result = m_Adapter.m_Task.Observe(m_Adapter.m_Scene);
        auto& result = m_Step.m_Result;
        const auto status = result.m_Status == ExperimentStatus::Success
            ? result.Validate(m_Adapter.m_Task.GetSchema()) : result.m_Status;
        if (status != ExperimentStatus::Success)
        {
            // Worldは進んでいるため、診断用の消費件数を返し、Episodeの再初期化を要求する。
            Fail(status);
            return;
        }

        result.m_DecisionTick = ++m_Adapter.m_Clock.m_DecisionTick;
        result.m_PhysicsTick = ++m_Adapter.m_Clock.m_PhysicsTick;
        m_Adapter.m_IsActive = result.m_Terminal == false && result.m_Truncated == false;
        m_Frame.m_Steps.push_back(std::move(m_Step));
    }

private:
    void Fail(ExperimentStatus status)
    {
        m_Adapter.m_IsActive = false;
        m_Frame.m_Status = status;
    }

    SceneEnvironmentAdapter& m_Adapter;
    std::span<const Action> m_Actions;
    SceneExperimentFrame& m_Frame;
    EnvironmentStep m_Step;
};

SceneEnvironmentAdapter::SceneEnvironmentAdapter(Scene& scene, SceneExperimentTask& task)
    : m_Scene(scene), m_Task(task)
{
}

ExperimentStatus SceneEnvironmentAdapter::BeginEpisode(Observation& initial)
{
    if (m_IsUpdating || m_Scene.IsRewindPreviewing())
    {
        return ExperimentStatus::InvalidInput;
    }
    auto result = m_Task.Observe(m_Scene);
    const auto status = result.m_Status == ExperimentStatus::Success
        ? result.m_Observation.Validate(m_Task.GetSchema()) : result.m_Status;
    if (status != ExperimentStatus::Success)
    {
        return status;
    }

    initial = std::move(result.m_Observation);
    m_Clock = {};
    m_SceneLifetime = m_Scene.m_SnapshotLifetimeId;
    m_WorldTick = m_Scene.GetPhysicsSimulationWorld().GetSimulationTick();
    m_RestoreCount = m_Scene.GetSnapshotRestoreCount();
    m_IsActive = true;
    return ExperimentStatus::Success;
}

SceneExperimentFrame SceneEnvironmentAdapter::AdvanceFrame(float deltaSeconds, std::span<const Action> actions)
{
    SceneExperimentFrame frame;
    if (m_IsUpdating || m_IsActive == false || std::isfinite(deltaSeconds) == false || deltaSeconds < 0)
    {
        frame.m_Status = ExperimentStatus::InvalidInput;
        return frame;
    }
    if (IsCurrent() == false)
    {
        frame.m_Status = ExperimentStatus::StaleResult;
        m_IsActive = false;
        return frame;
    }

    frame.m_Steps.reserve(std::min(actions.size(), static_cast<std::size_t>(m_Scene.GetMaxPhysicsStepsPerFrame())));
    FrameControl control(*this, actions, frame);
    m_IsUpdating = true;
    try
    {
        if (m_Scene.UpdateWithFixedStepControl(deltaSeconds, control) == false)
        {
            frame.m_Status = ExperimentStatus::InvalidInput;
        }
    }
    catch (...)
    {
        m_IsUpdating = false;
        m_IsActive = false;
        throw;
    }
    m_IsUpdating = false;

    if (frame.m_Status == ExperimentStatus::Success && IsCurrent() == false)
    {
        frame.m_Status = ExperimentStatus::StaleResult;
        m_IsActive = false;
    }
    return frame;
}

float SceneEnvironmentAdapter::GetFixedDeltaSeconds() const noexcept
{
    return m_Scene.GetFixedPhysicsDeltaTime();
}

ExperimentClock SceneEnvironmentAdapter::GetClock() const noexcept
{
    return m_Clock;
}

bool SceneEnvironmentAdapter::IsCurrent() const
{
    return m_Scene.m_SnapshotLifetimeId == m_SceneLifetime
        && m_Scene.GetSnapshotRestoreCount() == m_RestoreCount
        && m_Scene.GetPhysicsSimulationWorld().GetSimulationTick() == m_WorldTick;
}
}
