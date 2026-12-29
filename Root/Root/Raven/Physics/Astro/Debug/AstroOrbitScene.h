#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Debug/DebugTrail.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
namespace ph::tests
{
struct AstroOrbitSceneTests;
}

enum class AstroOrbitPreset
{
    StarPlanetMoon,
    FigureEight
};

// ============================================================================
// AstroOrbitScene
// ============================================================================
// AstroWorldの重力だけで動く3体の軌道を表示する検証用Sceneです。
//
// Tab   : 恒星・惑星・衛星と、等質量3体の8の字軌道を切り替える
// R     : 現在の軌道を初期状態へ戻す
// Space : 一時停止と再開
// T     : 軌跡の表示を切り替える
//
// 長さ、質量、重力定数はScene用の無次元単位です。TransformとRigidBodyがfloatで状態を保持するため、
// SI単位の天体の値は使いません。軌道はY = 0の平面に置きます。
class AstroOrbitScene final : public Scene, public SceneRewindParticipant
{
public:
    explicit AstroOrbitScene(Application& application);
    ~AstroOrbitScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

    const char* GetRewindName() const override { return "AstroOrbitScene"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

private:
    class RewindState;

    friend struct ph::tests::AstroOrbitSceneTests;
    // 描画Resourceを作らずに物理と操作を確認するSelf Test用です。
    AstroOrbitScene();

    static constexpr std::size_t s_BodyCount = 3u;
    // 軌跡は12秒分です。どちらの軌道も1周は13秒前後なので、先頭が末尾に重なる手前で消えます。
    static constexpr std::size_t s_TrailCapacity = 180u;
    static constexpr uint64_t s_TrailIntervalSteps = 4u;

    void CreateBodies(const Ref<Mesh>& mesh, const std::array<Ref<Material>, s_BodyCount>& materials);
    // 天体、重力定数、視点を指定した軌道の初期状態へ揃えます。リセットと切り替えの共通経路です。
    void ApplyPreset(AstroOrbitPreset preset);
    void DrawTrails();
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    // Entityの所有者はSceneです。軌道を切り替えても作り直さず、状態だけを書き換えます。
    std::array<Entity, s_BodyCount> m_Bodies{};
    Entity m_Camera;
    AstroOrbitPreset m_Preset = AstroOrbitPreset::StarPlanetMoon;

    ph::DebugTrail m_Trail{ s_BodyCount, s_TrailCapacity };
    float m_TrailPointSize = 0.1f;
    bool m_IsTrailVisible = true;

    uint64_t m_StepCount = 0u;
    bool m_IsPaused = false;
    ph::DebugTextOverlay m_StatusText;
    // 他のメンバーより先に解除されるよう、最後に置きます。
    SceneRewindRegistration m_RewindRegistration = RegisterRewindParticipant(*this);
};
}
