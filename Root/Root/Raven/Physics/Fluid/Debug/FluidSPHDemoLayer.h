#pragma once

#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Physics/Fluid/FluidCouplingBinding.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Renderer/Layer/Layer.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Scene/Entity.h"
#include "Raven/Scene/SceneRewindParticipant.h"

namespace Raven
{

class Application;
class Material;
class Mesh;
class Pipeline;
class Scene;
class Camera;
class Shader;

Scope<Layer> CreateSceneFluidVerificationLayer(Application& application, bool& hasPassed);

// ============================================================================
// Fluid SPH Demo Layer
// ============================================================================
// SPHSolverのParticleを1つの結合Sphere Meshへ同期し、Game View / Scene View上で
// Density -> Pressure -> Force -> Integration -> Collider Coupling の結果を目視確認します。
// Simulation本体はSPHSolverへ閉じ、Scene Collider / RigidBodyとの接続実装はFluidWorldへ集約します。
// Fixed Step実行はFluidSimulationParticipantとしてPhysicsSimulationWorldへ参加します。
class FluidSPHDemoLayer final : public Layer
{
public:
    explicit FluidSPHDemoLayer(Application& application);

    void OnAttach() override;
    void OnDetach() override;
    void OnActiveSceneChanging(Scene* scene) override;
    void OnActiveSceneChanged(Scene* scene) override;
    void OnUpdate(float deltaTime) override;
    void OnRender() override;

    void RenderResidentParticles(const Camera& camera);
    const ph::SceneFluidSimulation& GetSimulation() const;
    uint64_t GetResidentDrawCount() const;

private:
    void CreateParticles();
    void CreateRenderEntities();
    void CreateDemoTank();
    void SynchronizeRenderEntities();
    void ApplySceneSettings(Scene& scene, const ph::SceneFluidSettings& settings);
    void ReleaseResidentRenderer();

    // RestDensity付近を水色、低密度/負圧側を青、高密度/正圧側を赤へ写像します。
    // DensityとPressureを分けて参照することで、将来EOSを非線形化しても可視化側を拡張できます。
    math::Vec3 ComputeParticleDebugColor(const ph::FluidParticle& particle) const;

private:
    Application& m_Application;
    ph::SceneFluidSimulation m_Simulation;
    // 流体の再生を止めている間も同じ粒子を戻せるよう、FluidWorldへの登録とは別に保持します。
    SceneRewindRegistration m_RewindRegistration;
    uint64_t m_SnapshotRestoreCount = 0u;
    std::vector<ph::FluidParticle>& m_Particles;
    ph::FluidCouplingBinding& m_CouplingBinding;
    std::vector<ph::FluidParticle> m_InitialParticles;
    ph::SPHSettings m_SphSettings;
    Ref<RHIComputeCommandEncoder> m_FluidEncoder;
    Ref<Shader> m_ResidentShader;
    uint32_t m_ResidentVertexArray = 0u;
    uint64_t m_ResidentDrawCount = 0u;
    bool m_IsRegistered = false;

    std::vector<Entity> m_ParticleEntities;
    // 水槽壁と落下テストBodyもLayerの寿命に合わせて明示的に破棄します。
    std::vector<Entity> m_DemoEntities;
    Ref<Mesh> m_ParticleMesh;
    Ref<Mesh> m_DemoCubeMesh;

    // Particleは1つのDynamic Meshへ結合し、頂点色で密度を可視化します。
    // 数千個のEntity / Material / Draw Callを作らず、Topologyと作業Bufferを再利用して
    // 毎frameの位置・色だけを1回のGPU uploadへまとめます。
    Ref<Pipeline> m_ParticlePipeline;
    Ref<Mesh> m_ParticleBatchMesh;
    Ref<Material> m_ParticleBatchMaterial;
    std::vector<MeshVertex> m_ParticleTemplateVertices;
    std::vector<MeshVertex> m_ParticleBatchVertices;
};

} // namespace Raven
