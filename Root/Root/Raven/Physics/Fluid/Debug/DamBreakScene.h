#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Physics/Debug/DebugTextOverlay.h"
#include "Raven/Physics/Fluid/Debug/FluidSurfaceRenderer.h"
#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/Shader/Shader.h"
#include "Raven/Scene/Scene.h"

namespace Raven
{
class Application;
class Material;
class Mesh;
namespace ph::tests
{
struct DamBreakSceneTests;
}

// ============================================================================
// DamBreakScene
// ============================================================================
// 水槽の片側に寄せた水柱が崩れ、反対側の壁へ当たる様子をSPHで表示する検証用Sceneです。
// 水槽と水柱はLobovskyらの実験(arXiv:1308.0115、初期水深300 mm)を各辺10倍にした形です。
// 先端位置と時刻を初期水深と重力で無次元化すると、大きさが違っても実験と比べられます。
//
// V     : 水面と粒子の表示を切り替える
// B     : 軽い箱と重い箱を落とす。もう一度押すと取り除く
// R     : 初期状態へ戻す
// Space : 一時停止と再開
//
// 水面の表示はOpenGLだけで使えます。それ以外の環境では粒子を表示します。
// 実験の仕切り板は上へ引き抜かれますが、このSceneでは最初から仕切りがない状態で始めます。
class DamBreakScene final : public Scene
{
public:
    explicit DamBreakScene(Application& application);
    ~DamBreakScene() override;

    void OnCreate() override;
    void OnRender() override;
    void OnEvent(Event& event) override;
    void OnAfterPhysicsStep() override;
    bool ShouldUpdateSimulation() const override;

private:
    friend struct ph::tests::DamBreakSceneTests;
    // 描画Resourceを作らずに計算と操作を確認するSelf Test用です。
    DamBreakScene();

    static constexpr std::size_t s_LightBox = 0u;
    static constexpr std::size_t s_HeavyBox = 1u;
    static constexpr std::size_t s_BoxCount = 2u;

    // cubeとmaterialがnullptrなら、見た目を持たない当たり判定だけを作ります。
    void CreateTank(const Ref<Mesh>& cube, const Ref<Material>& floorMaterial, const Ref<Material>& wallMaterial);
    void CreateCamera();
    Ref<MeshGeometry> CreateParticleGeometry();
    void ResetFluid();
    void SetBoxesPlaced(bool isPlaced);
    void UpdateFront();
    void UpdateParticleGeometry();
    void CreateSurface();
    // 水面の表示へ切り替えられない環境では、粒子の表示のままにします。
    void SetSurfaceVisible(bool isVisible);
    void RenderView(float width, float height);
    double GetTime() const;
    // 時刻に sqrt(g / H) を掛けた無次元時刻です。
    double GetDimensionlessTime(double time) const;
    std::vector<std::string> BuildStatusLines() const;

    Application* m_pApplication = nullptr;
    ShaderLibrary m_Shaders;
    ph::SceneFluidSimulation m_Simulation;
    // 計算本体と同じ水槽の境界を、箱との計算の後にもう一度適用するために使います。
    ph::SPHSolver m_Boundary;

    Ref<Mesh> m_Cube;
    std::array<Ref<Material>, s_BoxCount> m_BoxMaterials;
    std::array<Entity, s_BoxCount> m_Boxes;
    bool m_AreBoxesPlaced = false;

    // 粒子は1つのMeshへまとめ、頂点の位置と色だけを更新します。
    Ref<MeshGeometry> m_ParticleGeometry;
    Ref<Mesh> m_ParticleMesh;
    std::vector<MeshVertex> m_ParticleTemplate;
    std::vector<MeshVertex> m_ParticleVertices;
    bool m_IsGeometryDirty = true;
    Entity m_Water;
    // 水面を描けない環境ではnullptrのままです。
    Scope<ph::FluidSurfaceRenderer> m_Surface;
    bool m_IsSurfaceVisible = false;

    Entity m_Camera;
    std::uint64_t m_StepCount = 0u;
    // 先端位置は水柱側の壁からの距離を初期水深で割った値です。
    double m_Front = 0.0;
    // 反対側の壁へ届いた時刻です。届くまでは負の値を持ちます。
    double m_ArrivalTime = -1.0;
    bool m_IsPaused = false;
    ph::DebugTextOverlay m_StatusText;
};
}
