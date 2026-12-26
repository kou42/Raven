#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Math/MathVector.h"
#include "Raven/Physics/SoftBody/SoftBodyParticle.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
class MeshDeformationInstance;
class MeshGeometry;
class SoftBodyJellyMeshDeformer;
namespace ph::tests
{
struct SoftBodySqueezeSceneTests;
}

// ============================================================================
// SoftBodySqueezeScene
// ============================================================================
// 柔らかい球を操作し、2本の円筒の隙間を通り抜けさせる検証用Sceneです。
//
// W / A / S / D : 画面の上 / 左 / 下 / 右へ球を押す
// Tab           : 斜めと真上の視点を切り替える
// R             : 球を初期状態へ戻す
// P             : 120フレームの計算時間、体積、めり込みを計測する
//
// EntityのScaleは1、Positionは原点なので、SoftBodyのローカル座標とWorld座標は一致します。
class SoftBodySqueezeScene final : public Scene
{
public:
    explicit SoftBodySqueezeScene(Application& application);
    ~SoftBodySqueezeScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;

protected:
    void OnUpdateGame(float dt) override;
    void OnBeforePhysicsStep() override;
    void OnAfterPhysicsStep() override;

private:
    friend struct ph::tests::SoftBodySqueezeSceneTests;
    SoftBodySqueezeScene();

    void CreateBall(const Ref<Material>& material);
    void CreateRoom(const Ref<Material>& floorMaterial, const Ref<Material>& pillarMaterial);
    void ResetBall();
    void ToggleView();
    math::Vec3 ComputeAverageVelocity() const;
    void UpdatePassCount();
    void PrintMeasurement();

    struct Measurement
    {
        std::chrono::steady_clock::time_point m_StepStart;
        double m_StepMilliseconds = 0.0;
        double m_PeakStepMilliseconds = 0.0;
        unsigned int m_Steps = 0u;
        unsigned int m_Frames = 0u;
        float m_MinimumVolume = 1.0f;
        float m_MaximumPenetration = 0.0f;
    };

    Application* m_pApplication = nullptr;
    ShaderLibrary m_Shaders;
    Entity m_Camera;
    Entity m_Ball;
    Ref<Mesh> m_Cube;
    Ref<MeshDeformationInstance> m_BallInstance;
    // m_BallInstanceが所有します。
    SoftBodyJellyMeshDeformer* m_pBallDeformer = nullptr;
    std::vector<ph::SoftBodyParticle> m_InitialParticles;
    float m_RestVolume = 0.0f;

    // 画面の右を+X、上を-Zとする入力方向です。長さは1以下に保ちます。
    math::Vec3 m_PushDirection{};
    // 球全体が最後に抜けた側です。+1は+Z側、-1は-Z側を表します。
    int m_Side = 1;
    bool m_HasEnteredGap = false;
    int m_PassCount = 0;
    bool m_IsTopView = false;
    std::optional<Measurement> m_Measurement;
};
}
