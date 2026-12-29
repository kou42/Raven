#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Thermal/ThermalBody.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
namespace ph::tests
{
struct ThermalContactSceneTests;
}

// ============================================================================
// ThermalContactScene
// ============================================================================
// 剛体の接触から作られる熱接触を使い、伝導と融解を確認する検証用Sceneです。
//
// 左 : 高温の鉄の箱を低温の鉄の箱へ載せます。2つの温度は同じ値へ近づきます。
// 右 : 高温の鉄の台へ氷を載せます。氷は融点で温度が止まり、その間は液相率だけが増えます。
//
// R     : 初期状態へ戻す
// Space : 一時停止と再開
// L     : 上の箱と氷を持ち上げて接触を切る。もう一度押すと下ろす
//
// 氷は液体として流れません。液相率を色と高さだけで表します。
class ThermalContactScene final : public Scene, public SceneRewindParticipant
{
public:
    explicit ThermalContactScene(Application& application);
    ~ThermalContactScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

    const char* GetRewindName() const override { return "ThermalContactScene"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

private:
    class RewindState;

    friend struct ph::tests::ThermalContactSceneTests;
    // 描画Resourceを作らずに物理と操作を確認するSelf Test用です。
    ThermalContactScene();

    static constexpr std::size_t s_HotBox = 0u;
    static constexpr std::size_t s_ColdBox = 1u;
    static constexpr std::size_t s_Ice = 2u;
    static constexpr std::size_t s_Plate = 3u;
    static constexpr std::size_t s_BodyCount = 4u;

    void CreateBodies(const Ref<Mesh>& cube, const Ref<Material>& floorMaterial);
    void ResetBodies();
    void SetLifted(bool isLifted);
    const ph::ThermalBody& GetThermalBody(std::size_t index) const;
    // 0 Kの固体を0 Jとした、4つの物体の顕熱と融解潜熱の合計です。
    double ComputeTotalHeat() const;
    void DrawBodies();
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    Ref<Mesh> m_Cube;
    // 温度ごとに色を変えるため、物体ごとに別のMaterialを持ちます。
    std::array<Ref<Material>, s_BodyCount> m_Materials{};
    // Entityの所有者はSceneです。リセットでは作り直さず、状態だけを書き換えます。
    std::array<Entity, s_BodyCount> m_Bodies{};
    Entity m_Camera;

    uint64_t m_StepCount = 0u;
    bool m_IsPaused = false;
    bool m_IsLifted = false;
    ph::DebugTextOverlay m_StatusText;
    // 他のメンバーより先に解除されるよう、最後に置きます。
    SceneRewindRegistration m_RewindRegistration = RegisterRewindParticipant(*this);
};
}
