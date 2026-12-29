#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Electromagnetism/YeeFDTD.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{
class Application;
class Mesh;
class MeshGeometry;
namespace ph::tests
{
struct YeeWaveSceneTests;
}

// ============================================================================
// YeeWaveScene
// ============================================================================
// YeeFDTDの電磁波が水平な断面を広がる様子を、電場の高さと色で表示する検証用Sceneです。
// 電場は断面に垂直な成分だけを持ちます。上向きを赤、下向きを青で示します。
//
// Tab   : 境界を周期、完全導体、吸収の順に切り替えて最初から始める
// R     : 初期状態へ戻す
// Space : 一時停止と再開
//
// 長さ、時間、電場は無次元です。YeeFDTDには途中で波源を加えるAPIがないため、
// 初期値として置いた山が広がる様子だけを扱います。
class YeeWaveScene final : public Scene, public SceneRewindParticipant
{
public:
    explicit YeeWaveScene(Application& application);
    ~YeeWaveScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

    const char* GetRewindName() const override { return "YeeWaveScene"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

private:
    class RewindState;

    friend struct ph::tests::YeeWaveSceneTests;
    // 描画Resourceを作らずに計算と操作を確認するSelf Test用です。
    YeeWaveScene();

    // 1辺の頂点数は、電場の標本点と同じ s_CellCount + 1 です。
    static constexpr std::uint32_t s_CellCount = 48u;
    // Debug構成でも固定ステップに収まるよう、電磁波は2ステップに1回だけ進めます。
    static constexpr std::uint64_t s_StepInterval = 2u;

    Ref<MeshGeometry> CreateGeometry() const;
    void CreateCamera();
    // 計算を初期値から作り直します。リセットと境界の切り替えの共通経路です。
    void ResetField(ph::YeeBoundary boundary);
    void UpdateGeometry();
    double GetFieldTimeStep() const;
    double GetMaximumElectric() const;
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    Ref<MeshGeometry> m_Geometry;
    Ref<Mesh> m_Mesh;
    Entity m_Camera;

    std::optional<ph::YeeFDTD> m_Field;
    ph::YeeBoundary m_Boundary = ph::YeeBoundary::Periodic;
    // エネルギーは周期境界でだけ求められます。
    std::optional<ph::YeePeriodicDiagnostics> m_Diagnostics;
    std::uint64_t m_StepCount = 0u;
    bool m_IsPaused = false;
    bool m_IsGeometryDirty = true;
    ph::DebugTextOverlay m_StatusText;
    // 他のメンバーより先に解除されるよう、最後に置きます。
    SceneRewindRegistration m_RewindRegistration = RegisterRewindParticipant(*this);
};
}
