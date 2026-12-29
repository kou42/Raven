#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Debug/PhysicsDebugRenderer.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
namespace ph
{
class GridThermalCoupling;
struct ElectromagneticPotentialResult;
namespace tests
{
struct JouleHeatingSceneTests;
}
}

// ============================================================================
// JouleHeatingScene
// ============================================================================
// 中央が細い導体へ左右の電極から電流を流し、ジュール熱による温度上昇を表示する検証用Sceneです。
// 電流が集まる細い部分が先に熱くなり、熱は伝導で周りへ広がります。
//
// E     : 電流を入れる / 切る
// G     : 格子温度の断面表示(PhysicsDebugRenderer)を切り替える
// R     : 初期状態へ戻す
// Space : 一時停止と再開
//
// 格子の外周は断熱なので、供給した熱はすべて格子の熱エネルギーになります。
// GridTemperatureFieldの熱物性は格子内で一様です。このため、低く表示する絶縁体にも導体と同じ値を使います。
class JouleHeatingScene final : public Scene, public SceneRewindParticipant
{
public:
    explicit JouleHeatingScene(Application& application);
    ~JouleHeatingScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

    const char* GetRewindName() const override { return "JouleHeatingScene"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

private:
    class RewindState;

    friend struct ph::tests::JouleHeatingSceneTests;
    // 描画Resourceを作らずに物理と操作を確認するSelf Test用です。
    JouleHeatingScene();

    static constexpr std::size_t s_ColorCount = 64u;

    // 電位を解き、温度場を登録します。解けない場合はfalseを返します。
    bool InitializeSimulation();
    void ResetTemperature();
    void SetCurrentEnabled(bool isEnabled);
    double GetStoredHeat() const;
    void DrawCells();
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    Ref<Mesh> m_Cube;
    // 描画待ちのMaterialは上書きできません。セルごとには作らず、温度を段階に分けて共有します。
    std::array<Ref<Material>, s_ColorCount> m_Palette{};
    Entity m_Camera;

    // 導体の形と電圧は変わらないため、電位は1回だけ解きます。
    std::shared_ptr<const ph::ElectromagneticPotentialResult> m_Electrical;
    std::shared_ptr<ph::GridThermalCoupling> m_Thermal;
    double m_Power = 0.0;        // [W]
    double m_InitialEnergy = 0.0; // [J]
    double m_SuppliedHeat = 0.0; // [J]

    uint64_t m_StepCount = 0u;
    bool m_IsPaused = false;
    bool m_IsCurrentEnabled = true;
    ph::PhysicsDebugRenderer m_DebugRenderer;
    ph::DebugTextOverlay m_StatusText;
    // 他のメンバーより先に解除されるよう、最後に置きます。
    SceneRewindRegistration m_RewindRegistration = RegisterRewindParticipant(*this);
};
}
