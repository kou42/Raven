#pragma once

#include "Raven/Experiment/Core/Environment.h"
#include "Raven/Experiment/Core/ExperimentClock.h"

#include <span>

namespace Raven
{
class Scene;

namespace experiment
{
class SceneExperimentTask
{
public:
    virtual ~SceneExperimentTask() = default;
    virtual const ExperimentSchema& GetSchema() const noexcept = 0;
    // 固定tickで解決済みactionをそのまま適用する。既存の物理前hookから参照する入力もここで設定する。
    // 失敗時はSceneを変更しない。実験の入力先は、通常のフレーム入力と同時に書き換えない。
    virtual ExperimentStatus ApplyAction(Scene& scene, const Action& action) = 0;
    // 同期済みの物理状態を読む。フレーム末尾に同期される描画資源や入力デバイスは参照しない。
    virtual StepResult Observe(const Scene& scene) = 0;
};

struct SceneExperimentFrame
{
    ExperimentStatus m_Status = ExperimentStatus::Success;
    // 適用に成功したactionの先頭からの件数。適用後に物理や観測が失敗した分も含む。
    std::size_t m_ConsumedActions = 0;
    std::vector<EnvironmentStep> m_Steps;
};

class SceneEnvironmentAdapter final
{
public:
    // SceneとTaskはAdapterより長く生存させ、Scene更新と同じThreadから使用する。
    SceneEnvironmentAdapter(Scene& scene, SceneExperimentTask& task);
    SceneEnvironmentAdapter(const SceneEnvironmentAdapter&) = delete;
    SceneEnvironmentAdapter& operator=(const SceneEnvironmentAdapter&) = delete;

    // 呼び出し側が初期化したSceneを起点にする。Sceneの作成や巻き戻しは呼び出し側の責務。
    ExperimentStatus BeginEpisode(Observation& initial);
    // 通常のScene::OnUpdateに代えてフレームごとに1回呼ぶ。actionが尽きたstepは実行しない。
    SceneExperimentFrame AdvanceFrame(float deltaSeconds, std::span<const Action> actions);
    float GetFixedDeltaSeconds() const noexcept;
    ExperimentClock GetClock() const noexcept;

private:
    class FrameControl;
    bool IsCurrent() const;

    Scene& m_Scene;
    SceneExperimentTask& m_Task;
    ExperimentClock m_Clock;
    std::uint64_t m_SceneLifetime = 0;
    std::uint64_t m_WorldTick = 0;
    std::uint64_t m_RestoreCount = 0;
    bool m_IsActive = false;
    bool m_IsUpdating = false;
};
}
}
