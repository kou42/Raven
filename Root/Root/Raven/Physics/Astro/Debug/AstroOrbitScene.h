#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Scene/Scene.h"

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
class AstroOrbitScene final : public Scene
{
public:
    explicit AstroOrbitScene(Application& application);
    ~AstroOrbitScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

private:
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
    // ageは0が最新の点です。m_TrailCount未満を指定します。
    const math::Vec3& GetTrailPoint(std::size_t body, std::size_t age) const;
    void DrawTrails();
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    ShaderLibrary m_Shaders;
    // Entityの所有者はSceneです。軌道を切り替えても作り直さず、状態だけを書き換えます。
    std::array<Entity, s_BodyCount> m_Bodies{};
    Entity m_Camera;
    AstroOrbitPreset m_Preset = AstroOrbitPreset::StarPlanetMoon;

    // 古い点を上書きする固定長のリングバッファです。全天体で書き込み位置を共有します。
    std::array<std::array<math::Vec3, s_TrailCapacity>, s_BodyCount> m_Trails{};
    std::size_t m_TrailNext = 0u;
    std::size_t m_TrailCount = 0u;
    float m_TrailPointSize = 0.1f;
    bool m_IsTrailVisible = true;

    uint64_t m_StepCount = 0u;
    bool m_IsPaused = false;
    ph::DebugTextOverlay m_StatusText;
};
}
