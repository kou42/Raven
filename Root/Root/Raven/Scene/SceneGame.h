#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneRewindParticipant.h"
#include "Raven/Scene/SceneViewportRenderer.h"
#include "Raven/Renderer/Texture/Texture.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Math/MathMatrix.h"
#include "Raven/Physics/Debug/PhysicsDebugRenderer.h"
#include "Raven/Physics/Electromagnetism/ElectricField.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"
#include "Raven/Physics/Field/GravityField.h"
#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Physics/Thermal/TemperatureField.h"

#include "Raven/Animation/Debug/AnimationDebugOverlayRenderer.h"
#include "Raven/Gltf/Debug/HumanSkinningDebugLayer.h"
#include "Raven/Gltf/StaticSceneSpawner.h"

#include <optional>
#include <random>
#include <unordered_map>
#include <vector>

namespace Raven
{

class Application;
class FluidSPHDemoLayer;
struct SceneGamePreparedResources;

// ============================================================================
// SceneGame
// ============================================================================
// Runtime Sceneとして通常のSceneライフサイクルを実装すると同時に、Scene View用に
// SceneViewportRendererも実装します。
//
// Camera行列はSceneGameへミラーせず、描画時にCameraをRenderer::BeginScene()へ渡します。
// Game ViewはPrimary SceneCamera、Scene Viewは渡されたEditor Cameraを同じRenderScene()へ
// 流すことで、Material / PhysicsDebugを含む全描画がRenderer Camera Contextを共有します。
class SceneGame : public Scene, public SceneViewportRenderer, public SceneRewindParticipant
{
    // Human検証LayerはSceneGame共通Materialを利用するため、最小限のprivateアクセスだけを許可します。
    // Human Entity自体のLifetimeはHumanSkinningDebugLayer / SkinnedMeshSceneSpawner側が管理し、
    // SceneGameへ所有権を移譲しません。
    friend class Gltf::HumanSkinningDebugLayer;

public:
    explicit SceneGame(
        Application* application = nullptr,
        Ref<SceneGamePreparedResources> preparedResources = nullptr,
        bool enablePhysicsFieldDemo = false)
        : m_Application(application)
        , m_PreparedResources(std::move(preparedResources))
        , m_EnablePhysicsFieldDemo(enablePhysicsFieldDemo)
        , m_PhysicsDebugRenderer(*this)
        , m_AnimationDebugRenderer(*this)
    {
        // Human.glbが未配置でもLayer側が安全にskipします。
        // 実際のGLB読込はSceneGame::OnCreate()完了後、最初のUpdateまで遅延されます。
        PushLayer(CreateScope<Gltf::HumanSkinningDebugLayer>(*this));

        // TerrainもHumanと同じ遅延Load契約へ揃えます。
        // Raven/Assets/Models/Terrain.glb が未配置なら既存検証Sceneを変更せずskipします。
        PushLayer(CreateScope<Gltf::TerrainStaticSceneLayer>(*this));

        m_RewindRegistration = RegisterRewindParticipant(*this);
    }
    ~SceneGame() override;
    const char* GetSDFDebugStatus() const;
    const ph::SceneFluidSettings& GetFluidSettings() const;
    void SetFluidSettings(const ph::SceneFluidSettings& settings, bool shouldPersist = true);
    void SetFluidLayer(FluidSPHDemoLayer* pLayer);
    const ph::SceneFluidSimulation* GetFluidSimulation() const;
    uint64_t GetFluidResidentDrawCount() const;

    // Applicationの任意Physics Debug UIがRendererと同じ設定を編集する入口です。
    ph::PhysicsDebugSettings& GetPhysicsDebugSettings()
    {
        return m_PhysicsDebugRenderer.GetSettings();
    }

    virtual void OnCreate() override;
    virtual void OnDestroy() override;
    virtual void OnUpdateGame(float dt) override;
    virtual void OnRender() override;
    virtual void OnEvent(Event& e) override;

    // Scene ViewはEditor Cameraをそのまま描画入口へ渡します。
    // Runtime Cameraの状態を書き換えないため、Game ViewとScene ViewのCameraが完全に分離されます。
    void RenderWithCamera(const Camera& camera) override
    {
        RenderScene(camera);
    }

    // 球の一覧、球を作る乱数、StateMachine検証の時刻を戻します。
    // 一時停止、画面操作、流体の設定は利用者の操作なので、現在の値を維持します。
    const char* GetRewindName() const override { return "SceneGame"; }
    std::unique_ptr<SceneRewindState> CreateRewindState() const override;
    void CaptureRewindState(SceneRewindState& state) const override;
    bool CanRestoreRewindState(const SceneRewindState& state) const override;
    void RestoreRewindState(SceneRewindState& state) noexcept override;

protected:
    bool ShouldUpdateSimulation() const override { return m_IsPaused == false; }

private:
    struct PhysicsFieldDemo
    {
        ph::PointGravityField PointGravity;
        ph::UniformElectricField UniformElectric;
        ph::PointChargeElectricField PointCharge;
        ph::UniformMagneticField UniformMagnetic;
        ph::DipoleMagneticField Dipole;
        ph::UniformTemperatureField UniformTemperature;
        ph::GradientTemperatureField GradientTemperature;
        ph::SphericalTemperatureRegionField SphereTemperature;
        ph::BoxTemperatureRegionField BoxTemperature;
    };

    void CreatePhysicsFieldDemo();
    void DestroyPhysicsFieldDemo();
    void UpdateSDFDemo();
    struct SDFDemo;

    struct SphereBody
    {
        Entity EntityHandle;
        math::Vec3 Velocity{ 0.0f, 0.0f, 0.0f };
        math::Vec3 Tint{ 1.0f, 1.0f, 1.0f };
        float Radius = 0.5f;
    };

    class RewindState;

    float RandomRange(float minValue, float maxValue);
    void SpawnSphereBatch(int count);
    void ClearSphereBatch();
    int ComputeOptimizedSpawnCount() const;

    // Box物理の目視確認用Entityを生成します。
    // SceneGameは「何を置くか」だけを担当し、Cube頂点生成はPrimitiveMeshFactoryへ分離します。
    void SpawnBoxTestBody();

    // AnimationClip -> Animator -> AnimatorComponent -> SceneAnimationSystem の
    // 一連の再生経路を目視確認するためのCubeを生成します。
    // Physics Componentを付けないことで、Transformの所有者をSceneAnimationSystemだけに限定します。
    void SpawnAnimationTestCube();

    // StateMachine検証CubeへSpeed / Grounded / Jumpを自動入力します。
    // Physicsや実入力に依存しない決定的なシーケンスにすることで、Transition実装だけを
    // Scene上で切り分けて目視確認できるようにします。
    void UpdateAnimationStateMachineTest(float deltaTime);

    // ========================================================================
    // Runtime Camera
    // ========================================================================
    // Primary Camera EntityのTransform/CameraComponentを同期し、実際に利用するSceneCameraを返します。
    // SceneGameはView/Projectionを保持せず、Cameraオブジェクト自体を正規データとして扱います。
    SceneCamera* UpdateRuntimeCamera();

    // 指定CameraでScene本体を描画する共通入口です。
    // Game View / Scene Viewの差は引数Cameraだけに限定し、Renderer Camera Contextを確定します。
    //
    // 描画対象はSceneGame固有の所有リストではなく、
    // View<TransformComponent, MeshRendererComponent>()を正規データとして直接走査します。
    // そのためCloth/JellyなどScene外部のLayerが生成した通常Entityも、MeshRendererComponentを
    // 持つだけでGame View / Scene Viewの両方へ自動的に参加できます。
    void RenderScene(const Camera& camera);

    // ========================================================================
    // Mouse Drag Impulse / Physics Ray Picking
    // ========================================================================
    // Mouse PickingはPrimary SceneCameraのViewを直接参照します。
    // SceneGameにCamera行列を複製しないことで、描画Cameraとの状態二重化を防ぎます。
    void UpdateMouseDragImpulse();
    void UpdatePauseNavigation();
    void PushPauseScreen();
    bool BuildMouseRay(const math::Vec2& screenPoint, math::Vec3& outOrigin, math::Vec3& outDirection) const;

    Application* m_Application = nullptr;
    FluidSPHDemoLayer* m_pFluidLayer = nullptr;
    ph::SceneFluidSettings m_FluidSettings;
    Ref<SceneGamePreparedResources> m_PreparedResources;
    bool m_EnablePhysicsFieldDemo = false;
    std::optional<PhysicsFieldDemo> m_PhysicsFieldDemo;
    Ref<SDFDemo> m_SDFDemo;
    bool m_WasPauseKeyPressed = false;
    bool m_IsPaused = false;
    bool m_PauseRequested = false;
    bool m_ResumeRequested = false;
    bool m_SettingsRequested = false;
    bool m_SettingsBackRequested = false;
    bool m_ReturnToTitleRequested = false;

    Ref<Mesh> m_Mesh;
    Ref<Material> m_Material;
    Ref<Mesh> m_ShadowMesh;
    Ref<Material> m_ShadowMaterial;

    Ref<Mesh> m_SphereMesh;
    Ref<Mesh> m_BoxMesh;

    // ========================================================================
    // SceneGame-owned Entity handles
    // ========================================================================
    // 「Sceneに存在する全Entity」を別配列で複製管理しません。
    // SceneGameが生成責務を持つ単体Entityは個別Handle、複数SphereはSphereBody配列が所有情報を保持します。
    // 外部Layerが生成したCloth/Jelly/Humanは各Layer自身が破棄責務を持ちます。
    std::vector<SphereBody> m_SphereBodies;
    std::unordered_map<EntityID, size_t> m_SphereBodyIndexByEntity;
    Entity m_RuntimeCameraEntity;
    Entity m_FloorEntity;
    Entity m_WaveEntity;
    Entity m_BoxEntity;
    Entity m_AnimationTestEntity;

    // 巻き戻した後に同じ球を作れるよう、乱数はSceneごとに所有します。
    std::mt19937 m_RandomGenerator{ std::random_device{}() };

    // StateMachine検証用の周期タイマーです。Animation再生時間とは分離し、
    // Parameter入力シーケンスの時間だけを管理します。
    float m_AnimationStateMachineTime = 0.0f;

    // ========================================================================
    // Debug Visualization
    // ========================================================================
    // Physics Debug: H/B/O/F/T/P/C/N
    // Animation Debug: Y
    // PhysicsDebugRendererはRenderer Camera Contextを参照するため、Game ViewではSceneCamera、
    // Scene ViewではEditor Cameraへ自動的に追従します。
    ph::PhysicsDebugRenderer m_PhysicsDebugRenderer;
    AnimationDebugOverlayRenderer m_AnimationDebugRenderer;

    bool m_WasSpacePressed = false;

    // 左ボタンの前フレーム状態を保持してPressed/Releasedのエッジを検出します。
    bool m_WasLeftMousePressed = false;
    Entity m_DraggedEntity{};
    math::Vec2 m_DragStartScreen{};

    // RayCastが返した「実際にクリックしたワールド座標」です。
    // ドラッグ終了まで保持し、AddImpulseAtPoint()の作用点として使用します。
    math::Vec3 m_DragHitPoint{};

    // Projectionとマウス座標を対応させるViewportサイズ。
    // ※Windowサイズに合わせたほうがいいかも。TODO：合わせる対応をする
    float m_ViewportWidth = 1920.0f;
    float m_ViewportHeight = 1080.0f;

    // Mouse Ray生成ではPrimary SceneCameraのFOVを毎回同期して利用します。
    float m_CameraFovY = 0.7854f;
    float m_MouseRayMaxDistance = 1000.0f;

    // ドラッグ距離1pxあたりのImpulse量。
    // 長すぎるドラッグによる極端な速度を避けるため最大ピクセル数も制限します。
    float m_DragImpulsePerPixel = 0.035f;
    float m_MaxDragPixels = 350.0f;
    float m_MinDragPixels = 3.0f;

    int m_MinSphereCount = 50;
    int m_MaxSphereCount = 100;
    float m_TargetSphereDensity = 0.015f;

    float m_Gravity = -9.8f;
    float m_SphereRadius = 0.5f;
    float m_FloorY = 0.0f;
    float m_BounceDamping = 0.65f;
    float m_GroundFriction = 3.0f;
    float m_BounceTangentialDamping = 0.92f;
    float m_StopVelocityEpsilon = 0.08f;

    float m_SpawnRangeXZ = 24.0f;
    float m_SpawnHeightMin = 6.0f;
    float m_SpawnHeightMax = 14.0f;
    float m_InitialVelocityXMin = -6.0f;
    float m_InitialVelocityXMax = 6.0f;
    float m_InitialVelocityZMin = -6.0f;
    float m_InitialVelocityZMax = 6.0f;
    float m_SphereScaleMin = 0.7f;
    float m_SphereScaleMax = 1.5f;

    SceneRewindRegistration m_RewindRegistration;
};

} // namespace Raven
