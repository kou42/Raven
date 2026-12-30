#include "Raven/Scene/Tests/SceneGameRewindSelfTests.h"
#include "Raven/Core/Application.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformationInstance.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Scene/SceneGame.h"
#include "Raven/Scene/SceneRewindHistory.h"
#include "Raven/Scene/SceneSnapshot.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace Raven::tests
{
namespace
{
constexpr int RecordedFrameCount = 100;
// 球を作り直すフレームです。前後のどちらへ戻しても、同じ乱数で同じ球ができることを確認します。
constexpr int RespawnFrame = 60;
constexpr int WarmUpUpdateCount = 5;
constexpr int MaximumWaitUpdateCount = 600;

class RewindInput final : public Input
{
public:
    int Frame = 0;

private:
    bool IsKeyPressedImpl(int keycode) override { return keycode == Key::Space && Frame == RespawnFrame; }
    bool IsMousePressedImpl(int) override { return false; }
    std::pair<float, float> GetMousePositionImpl() override { return { 0.0f, 0.0f }; }
    bool IsGamepadConnectedImpl(int) override { return false; }
    bool GetGamepadStateImpl(int, GamepadState&) override { return false; }
};

void Require(bool condition, const std::string& message)
{
    if (condition == false)
    {
        throw std::runtime_error("Scene game rewind self-test failed: " + message);
    }
}

void Append(std::string& bytes, float value)
{
    bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

void Append(std::string& bytes, const math::Vec3& value)
{
    Append(bytes, value.x);
    Append(bytes, value.y);
    Append(bytes, value.z);
}

// 一致しない場合に対象を特定できるよう、種類ごとに分けて読みます。
constexpr std::array<const char*, 4u> StateNames = { "transforms", "rigid bodies", "deformations", "fluids" };
using SceneValues = std::array<std::string, StateNames.size()>;

SceneValues ReadScene(SceneGame& scene)
{
    SceneValues values;
    std::string& transforms = values[0];
    std::string& bodies = values[1];
    std::string& deformations = values[2];
    std::string& fluids = values[3];
    for (auto [entity, transform] : scene.View<TransformComponent>())
    {
        transforms += std::to_string(entity.GetIndex()) + ':';
        Append(transforms, transform.Position);
        Append(transforms, transform.Rotation);
        Append(transforms, transform.Scale);
    }
    for (auto [entity, body] : scene.View<RigidBodyComponent>())
    {
        Append(bodies, body.LinearVelocity);
        Append(bodies, body.AngularVelocity);
    }
    for (auto [entity, deformation] : scene.View<MeshDeformationComponent>())
    {
        if (ph::SoftBodySolver* pSolver = deformation.Instance->GetDeformer()->GetSoftBodySolver(); pSolver != nullptr)
        {
            for (const ph::SoftBodyParticle& particle : pSolver->GetParticles())
            {
                Append(deformations, particle.Position);
                Append(deformations, particle.Velocity);
            }
        }
        for (const MeshVertex& vertex : deformation.Instance->GetMesh()->GetGeometry()->GetVertices())
        {
            Append(deformations, vertex.Position);
        }
    }
    for (ph::FluidSimulationParticipant* pFluid :
        scene.GetPhysicsSimulationWorld().GetFluidWorld().GetRegisteredSimulationParticipants())
    {
        for (const ph::FluidParticle& particle : *pFluid->GetFluidCouplingBinding()->Particles)
        {
            Append(fluids, particle.Position);
            Append(fluids, particle.Velocity);
            Append(fluids, particle.Density);
        }
    }
    return values;
}

std::string GetDifference(const SceneValues& left, const SceneValues& right)
{
    std::string names;
    for (std::size_t index = 0u; index < StateNames.size(); ++index)
    {
        if (left[index] != right[index])
        {
            names += std::string(names.empty() == true ? "" : ", ") + StateNames[index];
        }
    }
    return names;
}

double GetPercentile(std::vector<double> samples, double fraction)
{
    std::sort(samples.begin(), samples.end());
    return samples[static_cast<std::size_t>(fraction * static_cast<double>(samples.size() - 1u))];
}

// 保存と復元の時間と、1フレームの容量を出力します。合否には使いません。
void Measure(SceneGame& scene)
{
    using Clock = std::chrono::steady_clock;
    constexpr int SampleCount = 300;
    SceneSnapshot snapshot;
    SceneSnapshot workspace;
    std::vector<double> captures;
    std::vector<double> restores;
    for (int sample = 0; sample <= SampleCount; ++sample)
    {
        const Clock::time_point start = Clock::now();
        Require(snapshot.Capture(scene).IsSucceeded() == true, "a measured frame is captured");
        const Clock::time_point middle = Clock::now();
        Require(snapshot.Restore(scene, workspace).IsSucceeded() == true, "a measured frame is restored");
        const Clock::time_point end = Clock::now();
        // 最初の1回は領域を確保するため除きます。
        if (sample > 0)
        {
            captures.push_back(std::chrono::duration<double, std::milli>(middle - start).count());
            restores.push_back(std::chrono::duration<double, std::milli>(end - middle).count());
        }
    }
    std::cout << "measure,scene-game,capture_p50_ms=" << GetPercentile(captures, 0.5)
              << ",capture_p95_ms=" << GetPercentile(captures, 0.95)
              << ",restore_p50_ms=" << GetPercentile(restores, 0.5)
              << ",restore_p95_ms=" << GetPercentile(restores, 0.95)
              << ",bytes_per_frame=" << snapshot.GetAllocatedBytes() << '\n';
}

class SceneGameRewindTestLayer final : public Layer
{
public:
    SceneGameRewindTestLayer(Application& application, RewindInput& input, bool& hasPassed)
        : m_Application(application), m_Input(input), m_HasPassed(hasPassed)
    {
    }

    void OnUpdate(float) override
    {
        if (m_IsFinished == true)
        {
            return;
        }
        try
        {
            if (IsReady() == true)
            {
                m_IsFinished = true;
                Run(static_cast<SceneGame&>(*m_Application.GetScene()));
                m_HasPassed = true;
                std::cout << "[PASS] SceneGame rewind\n";
            }
        }
        catch (const std::exception& error)
        {
            m_IsFinished = true;
            std::cerr << "[FAIL] " << error.what() << '\n';
        }
        if (m_IsFinished == true)
        {
            m_Application.RequestExit();
        }
    }

private:
    bool IsReady()
    {
        auto* pGame = dynamic_cast<SceneGame*>(m_Application.GetScene());
        Require(pGame != nullptr, "the game scene is active");
        if (m_UpdateCount == 0)
        {
            // 保存済みの設定がGPU流体の場合でも、対応しているCPU流体で試験します。
            pGame->SetFluidSettings({}, false);
        }
        ++m_UpdateCount;
        Require(m_UpdateCount < MaximumWaitUpdateCount, "the CPU fluid starts");
        const ph::SceneFluidSimulation* pFluid = pGame->GetFluidSimulation();
        return m_UpdateCount > WarmUpUpdateCount && pFluid != nullptr
            && pFluid->GetBackend() == ph::SceneFluidSimulation::Backend::CPU && pFluid->GetStepGeneration() > 0u;
    }

    SceneValues Advance(SceneGame& scene, int frame)
    {
        // 実時間の長さに左右されないよう、Applicationの更新とは別に固定の時間で進めます。
        m_Input.Frame = frame;
        scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        return ReadScene(scene);
    }

    void Run(SceneGame& scene)
    {
        std::size_t deformationCount = 0u;
        for (auto [entity, deformation] : scene.View<MeshDeformationComponent>())
        {
            ++deformationCount;
        }
        Require(deformationCount >= 3u, "the cloth, the jelly and the wave are in the scene");
        Require(scene.EnableRewind(SceneRewindSettings{}) == true, "the rewind is enabled");
        std::vector<SceneValues> frames;
        for (int frame = 0; frame < RecordedFrameCount; ++frame)
        {
            frames.push_back(Advance(scene, frame));
            const SceneSnapshotStatus status = scene.GetRewindHistory()->GetLastCaptureStatus();
            Require(status.IsSucceeded() == true, "frame " + std::to_string(frame) + " is captured, unsupported="
                + (status.pPhysicsFeatureName != nullptr ? status.pPhysicsFeatureName : "none"));
        }
        Require(frames[RespawnFrame - 1] != frames[RespawnFrame], "the spheres are created again");
        for (const int framesAgo : { 1, 10, RecordedFrameCount - RespawnFrame - 1, RecordedFrameCount - RespawnFrame,
            RecordedFrameCount - RespawnFrame + 1, 59 })
        {
            Require(scene.RequestRewind(static_cast<std::size_t>(framesAgo)) == true, "a past frame is requested");
            for (int frame = RecordedFrameCount - framesAgo; frame < RecordedFrameCount; ++frame)
            {
                const std::string difference = GetDifference(Advance(scene, frame), frames[static_cast<std::size_t>(frame)]);
                Require(difference.empty() == true, "frame " + std::to_string(frame) + " is reproduced after rewinding "
                    + std::to_string(framesAgo) + ", different=" + difference);
            }
        }
        TestPreview(scene, frames);
        std::cout << "history,scene-game,frames=" << scene.GetRewindHistory()->GetStatistics().FrameCount
                  << ",bytes=" << scene.GetRewindHistory()->GetStatistics().ByteCount << '\n';
        scene.DisableRewind();
        Measure(scene);
    }

    // 確認モードで全フレームを行き来した後、最も古いフレームから再開し、元の結果との一致を確認します。
    // 表示する頂点も含めて比べるため、布やゼリーの見た目が選んだフレームに追従することも確認できます。
    void TestPreview(SceneGame& scene, const std::vector<SceneValues>& frames)
    {
        const int historyFrameCount = static_cast<int>(scene.GetRewindHistory()->GetStatistics().FrameCount);
        Require(historyFrameCount == 60, "the history is full before the preview");
        const auto show = [&](int framesAgo)
        {
            Require(scene.RequestRewindPreview(static_cast<std::size_t>(framesAgo)) == true, "a frame is selected");
            const int frame = RecordedFrameCount - 1 - framesAgo;
            // 確認中は、球を作り直すキーを押しても状態が変わりません。
            const std::string difference = GetDifference(Advance(scene, RespawnFrame), frames[static_cast<std::size_t>(frame)]);
            Require(difference.empty() == true, "frame " + std::to_string(frame) + " is shown, different=" + difference);
            Require(static_cast<int>(scene.GetRewindHistory()->GetStatistics().FrameCount) == historyFrameCount,
                "the preview keeps the history");
        };
        for (int framesAgo = 0; framesAgo < historyFrameCount; ++framesAgo)
        {
            show(framesAgo);
        }
        for (int framesAgo = historyFrameCount - 1; framesAgo >= 0; framesAgo -= 7)
        {
            show(framesAgo);
        }
        show(historyFrameCount - 1);
        Require(scene.ResumeFromRewindPreview() == true, "the preview is resumed");
        for (int frame = RecordedFrameCount - historyFrameCount + 1; frame < RecordedFrameCount; ++frame)
        {
            const std::string difference = GetDifference(Advance(scene, frame), frames[static_cast<std::size_t>(frame)]);
            Require(difference.empty() == true, "frame " + std::to_string(frame) + " is reproduced after the preview, different="
                + difference);
        }
    }

    Application& m_Application;
    RewindInput& m_Input;
    bool& m_HasPassed;
    int m_UpdateCount = 0;
    bool m_IsFinished = false;
};
}

std::unique_ptr<Input> CreateSceneGameRewindInput()
{
    return std::make_unique<RewindInput>();
}

Scope<Layer> CreateSceneGameRewindTestLayer(Application& application, Input& input, bool& hasPassed)
{
    return CreateScope<SceneGameRewindTestLayer>(application, static_cast<RewindInput&>(input), hasPassed);
}
}
