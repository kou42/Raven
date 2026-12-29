#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Debug/DebugTrail.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticSystem.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
class MeshGeometry;
namespace ph::tests
{
struct ChargedParticleSceneTests;
}

// ============================================================================
// ChargedParticleScene
// ============================================================================
// 磁気双極子の周りで、荷電粒子が磁力線に巻き付き、南北に往復しながら横へずれる様子を
// 表示する検証用Sceneです。正の粒子を赤と橙、負の粒子を青で示します。
//
// M     : 磁気力の計算をBoris法と従来の方法で切り替え、最初から始める
// T     : 軌跡の表示を切り替える
// R     : 初期状態へ戻す
// Space : 一時停止と再開
//
// 長さ、時間、電荷、質量は無次元です。粒子同士のクーロン力は無効にし、磁気力だけを扱います。
class ChargedParticleScene final : public Scene, public SceneRewindParticipant
{
public:
    explicit ChargedParticleScene(Application& application);
    ~ChargedParticleScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

    const char* GetRewindName() const override { return "ChargedParticleScene"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

private:
    class RewindState;

    friend struct ph::tests::ChargedParticleSceneTests;
    // 描画Resourceを作らずに物理と操作を確認するSelf Test用です。
    ChargedParticleScene();

    static constexpr std::size_t s_ParticleCount = 3u;
    // 軌跡は12秒分です。
    static constexpr std::size_t s_TrailCapacity = 240u;
    static constexpr std::uint64_t s_TrailIntervalSteps = 3u;

    // 観測値は固定ステップごとに更新します。
    struct ParticleState
    {
        // 磁気赤道面(Y = 0)を横切った回数です。
        std::uint32_t m_Crossings = 0u;
        // 双極子の軸の周りを回った角度(rad)です。1周を超えても0へ戻しません。
        double m_Drift = 0.0;
        double m_LastAngle = 0.0;
        // 0でなかった最後の高さです。
        float m_LastHeight = 0.0f;
    };

    void CreateParticles(const Ref<Mesh>& mesh, const std::array<Ref<Material>, s_ParticleCount>& materials);
    void CreateCamera();
    Ref<MeshGeometry> CreateFieldLineGeometry() const;
    // 磁気力の計算方法を選び、粒子を初期状態へ戻します。リセットと切り替えの共通経路です。
    void ResetParticles(ph::MagneticForceMode mode);
    std::array<math::Vec3, s_ParticleCount> GetPositions() const;
    void DrawTrails();
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    ph::DipoleMagneticField m_Field;
    std::array<Entity, s_ParticleCount> m_Particles;
    std::array<ParticleState, s_ParticleCount> m_States;
    Entity m_Camera;
    ph::MagneticForceMode m_Mode = ph::MagneticForceMode::Boris;

    ph::DebugTrail m_Trail{ s_ParticleCount, s_TrailCapacity };
    bool m_IsTrailVisible = true;
    std::uint64_t m_StepCount = 0u;
    // 開始後に、初速から最も離れた速さの相対差です。
    double m_MaximumSpeedChange = 0.0;
    bool m_IsPaused = false;
    ph::DebugTextOverlay m_StatusText;
    // 他のメンバーより先に解除されるよう、最後に置きます。
    SceneRewindRegistration m_RewindRegistration = RegisterRewindParticipant(*this);
};
}
