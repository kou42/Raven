#include "Raven/Physics/Astro/Debug/AstroOrbitScene.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Astro/AstroWorld.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/PrimitiveMeshFactory.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/SceneCameraSystem.h"

namespace Raven
{
namespace
{
struct BodyState
{
    float m_Mass = 1.0f;
    float m_Radius = 0.5f;
    math::Vec3 m_Position{};
    math::Vec3 m_Velocity{};
};

struct OrbitSetup
{
    double m_GravitationalConstant = 1.0;
    float m_CameraDistance = 10.0f;
    std::array<BodyState, 3> m_Bodies{};
};

// 天体同士がこの距離まで近づくと力の式が変わります。どちらの軌道も最短距離はこの値より十分に大きくなります。
constexpr double MinimumDistance = 0.01;
constexpr float CameraPitch = -1.0f;
// 視点までの距離に比例させ、どちらの軌道でも軌跡の点を画面上で同じ大きさにします。
constexpr float TrailPointSizeRatio = 0.006f;

// 惑星は恒星の周り、衛星は惑星の周りの円軌道速度を初期値とします。
// 衛星は恒星からも力を受けるため、実際の軌道は円からわずかにずれます。
OrbitSetup CreateStarPlanetMoon()
{
    constexpr float starMass = 400.0f;
    constexpr float planetMass = 4.0f;
    constexpr float moonMass = 0.01f;
    constexpr float planetDistance = 12.0f;
    constexpr float moonDistance = 0.6f;

    const float planetSpeed = std::sqrt((starMass + planetMass) / planetDistance);
    const float moonSpeed = planetSpeed + std::sqrt(planetMass / moonDistance);
    // 全運動量をゼロにして、系全体が画面外へ流れないようにします。
    const float starSpeed = -(planetMass * planetSpeed + moonMass * moonSpeed) / starMass;

    OrbitSetup setup{};
    setup.m_CameraDistance = 36.0f;
    setup.m_Bodies = {{
        { starMass, 1.5f, {}, { 0.0f, 0.0f, starSpeed } },
        { planetMass, 0.3f, { planetDistance, 0.0f, 0.0f }, { 0.0f, 0.0f, planetSpeed } },
        { moonMass, 0.12f, { planetDistance + moonDistance, 0.0f, 0.0f }, { 0.0f, 0.0f, moonSpeed } }
    }};
    return setup;
}

// ChencinerとMontgomeryの8の字解です。初期値はCarles Simóによります。
// A. Chenciner, R. Montgomery, arXiv:math/0011268
OrbitSetup CreateFigureEight()
{
    // 元の解はG = 1、質量1です。長さを5倍、時間を2倍にするとGは5^3 / 2^2倍になります。
    constexpr float lengthScale = 5.0f;
    constexpr float timeScale = 2.0f;
    constexpr float velocityScale = lengthScale / timeScale;
    const math::Vec3 position = math::Vec3{ 0.97000436f, 0.0f, 0.24308753f } * lengthScale;
    const math::Vec3 velocity = math::Vec3{ -0.93240737f, 0.0f, 0.86473146f } * velocityScale;

    OrbitSetup setup{};
    setup.m_GravitationalConstant = lengthScale * lengthScale * lengthScale / (timeScale * timeScale);
    setup.m_CameraDistance = 16.0f;
    setup.m_Bodies = {{
        { 1.0f, 0.35f, position, velocity * -0.5f },
        { 1.0f, 0.35f, position * -1.0f, velocity * -0.5f },
        { 1.0f, 0.35f, {}, velocity }
    }};
    return setup;
}
}

AstroOrbitScene::AstroOrbitScene() = default;
AstroOrbitScene::~AstroOrbitScene() = default;

AstroOrbitScene::AstroOrbitScene(Application& application)
    : m_pApplication(&application)
{
}

void AstroOrbitScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "Astro Orbit";
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    const auto createMaterial = [&](const math::Vec3& tint)
    {
        auto material = CreateRef<Material>(Renderer::CreateUnlitScenePipeline(pipeline));
        material->SetUniform("u_Tint", tint);
        material->SetUniform("u_Alpha", 1.0f);
        return material;
    };

    CreateBodies(PrimitiveMeshFactory::CreateSphere(16, 24),
        { createMaterial({ 1.0f, 0.75f, 0.2f }), createMaterial({ 0.3f, 0.65f, 1.0f }),
            createMaterial({ 0.9f, 0.9f, 0.9f }) });
}

void AstroOrbitScene::CreateBodies(
    const Ref<Mesh>& mesh, const std::array<Ref<Material>, s_BodyCount>& materials)
{
    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        Entity entity = CreateEntity("Celestial Body");
        entity.AddComponent<RigidBodyComponent>(RigidBodyComponent{});
        entity.AddComponent<ph::CelestialBodyComponent>(ph::CelestialBodyComponent{});

        // PhysicsWorldが力を積分する対象はColliderを持つEntityだけです。
        // Triggerにして、天体が接近しても重力以外の力を受けないようにします。
        ColliderComponent collider{};
        collider.Type = ColliderType::Sphere;
        collider.IsTrigger = true;
        entity.AddComponent<ColliderComponent>(collider);
        if (mesh != nullptr && materials[index] != nullptr)
        {
            entity.AddComponent<MeshRendererComponent>(MeshRendererComponent{ mesh, materials[index] });
        }
        m_Bodies[index] = entity;
    }

    m_Camera = CreateEntity("Orbit Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    ApplyPreset(AstroOrbitPreset::StarPlanetMoon);
}

void AstroOrbitScene::ApplyPreset(AstroOrbitPreset preset)
{
    m_Preset = preset;
    m_StepCount = 0u;
    // 前の軌道の点を残さないようにします。
    m_Trail.Clear();
    const OrbitSetup setup = preset == AstroOrbitPreset::FigureEight ? CreateFigureEight() : CreateStarPlanetMoon();

    ph::AstroWorld& astro = GetPhysicsSimulationWorld().GetAstroWorld();
    ph::GravitySolverSettings gravity{};
    gravity.GravitationalConstant = setup.m_GravitationalConstant;
    gravity.MinimumDistance = MinimumDistance;
    astro.SetGravitySolverSettings(gravity);

    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        const BodyState& state = setup.m_Bodies[index];
        TransformComponent transform{};
        transform.Position = state.m_Position;
        // Sphere Meshの半径は0.5なので、Scaleには直径を指定します。
        const float diameter = state.m_Radius * 2.0f;
        transform.Scale = { diameter, diameter, diameter };
        m_Bodies[index].GetComponent<TransformComponent>() = transform;
        m_Bodies[index].GetComponent<ColliderComponent>().Radius = state.m_Radius;

        // 速度以外の状態も残さないよう、剛体全体を初期値から作り直します。
        // 一様重力、減衰、休眠は軌道のエネルギーを変えるため無効にします。
        RigidBodyComponent body{};
        body.SetMass(state.m_Mass);
        body.LinearVelocity = state.m_Velocity;
        body.UseGravity = false;
        body.LinearDamping = 0.0f;
        body.AngularDamping = 0.0f;
        body.AllowSleep = false;
        m_Bodies[index].GetComponent<RigidBodyComponent>() = body;
    }

    m_TrailPointSize = setup.m_CameraDistance * TrailPointSizeRatio;
    // 原点を画面の中央に置き、軌道面を斜め上から見下ろします。
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = math::Vec3{ 0.0f, -std::sin(CameraPitch), std::cos(CameraPitch) } * setup.m_CameraDistance;
    view.Rotation = { CameraPitch, 0.0f, 0.0f };
}

class AstroOrbitScene::RewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<RewindState>(*this); }
    std::size_t GetAllocatedBytes() const override
    {
        return sizeof(RewindState) + s_BodyCount * s_TrailCapacity * sizeof(math::Vec3);
    }

    AstroOrbitPreset Preset = AstroOrbitPreset::StarPlanetMoon;
    uint64_t StepCount = 0u;
    ph::DebugTrail Trail{ s_BodyCount, s_TrailCapacity };
};

std::unique_ptr<SceneRewindState> AstroOrbitScene::CreateRewindState() const
{
    return std::make_unique<RewindState>();
}

void AstroOrbitScene::CaptureRewindState(SceneRewindState& state) const
{
    RewindState& destination = static_cast<RewindState&>(state);
    destination.Preset = m_Preset;
    destination.StepCount = m_StepCount;
    destination.Trail = m_Trail;
}

bool AstroOrbitScene::CanRestoreRewindState(const SceneRewindState& state) const
{
    // 軌道ごとに重力定数が違い、Solverの設定は過去へ戻らないため、軌道を切り替える前へは戻しません。
    return static_cast<const RewindState&>(state).Preset == m_Preset;
}

void AstroOrbitScene::RestoreRewindState(SceneRewindState& state) noexcept
{
    RewindState& source = static_cast<RewindState&>(state);
    m_StepCount = source.StepCount;
    std::swap(m_Trail, source.Trail);
}

void AstroOrbitScene::OnEvent(Event& event)
{
    Scene::OnEvent(event);
    if (event.Handled == true || event.GetEventType() != EventType::KeyPressed)
    {
        return;
    }

    const auto& key = static_cast<KeyPressedEvent&>(event);
    if (key.IsRepeat() == true)
    {
        return;
    }
    if (key.GetKeyCode() == Key::Tab)
    {
        ApplyPreset(m_Preset == AstroOrbitPreset::StarPlanetMoon
            ? AstroOrbitPreset::FigureEight : AstroOrbitPreset::StarPlanetMoon);
    }
    if (key.GetKeyCode() == Key::R)
    {
        ApplyPreset(m_Preset);
    }
    if (key.GetKeyCode() == Key::Space)
    {
        m_IsPaused = m_IsPaused == false;
    }
    if (key.GetKeyCode() == Key::T)
    {
        m_IsTrailVisible = m_IsTrailVisible == false;
    }
}

bool AstroOrbitScene::ShouldUpdateSimulation() const
{
    return m_IsPaused == false;
}

void AstroOrbitScene::OnAfterPhysicsStep()
{
    ++m_StepCount;
    if (m_StepCount % s_TrailIntervalSteps != 0u)
    {
        return;
    }
    // 表示を切っている間も記録し、再表示した時に途切れた軌跡にならないようにします。
    std::array<math::Vec3, s_BodyCount> positions;
    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        positions[index] = m_Bodies[index].GetComponent<TransformComponent>().Position;
    }
    m_Trail.Record(positions);
}

void AstroOrbitScene::DrawTrails()
{
    if (m_IsTrailVisible == false)
    {
        return;
    }
    for (std::size_t body = 0u; body < s_BodyCount; ++body)
    {
        // Explicit BackendはEntityが持つMeshだけをGPUへ用意するため、天体のMeshとMaterialを共用します。
        const auto& renderer = m_Bodies[body].GetComponent<MeshRendererComponent>();
        m_Trail.Draw(body, renderer.Mesh, renderer.Material, m_TrailPointSize);
    }
}

std::vector<std::string> AstroOrbitScene::BuildStatusLines() const
{
    // 最小幅320のウィンドウにも収まるよう、1行を25文字以内にします。
    std::ostringstream time;
    std::ostringstream energy;
    std::ostringstream angularMomentum;
    time << std::fixed << std::setprecision(2) << "TIME: "
        << static_cast<double>(m_StepCount) * GetFixedPhysicsDeltaTime() << " S";
    energy << "ENERGY: ";
    angularMomentum << "ANGULAR MOM.: ";
    if (m_StepCount == 0u)
    {
        // 診断値は固定ステップの中で更新されます。リセット直後は前の軌道の値が残っているため表示しません。
        energy << "-";
        angularMomentum << "-";
    }
    else
    {
        const auto& diagnostics = GetPhysicsSimulationWorld().GetAstroWorld().GetLastDiagnostics();
        energy << std::fixed << std::setprecision(4) << diagnostics.TotalEnergy;
        angularMomentum << std::fixed << std::setprecision(4) << diagnostics.TotalAngularMomentum.Length();
    }

    return {
        m_Preset == AstroOrbitPreset::FigureEight ? "FIGURE-EIGHT" : "STAR-PLANET-MOON",
        time.str(),
        energy.str(),
        angularMomentum.str(),
        // AstroWorldは力を計算する前の状態を診断するため、上の2つはTIMEより1ステップ前の値です。
        "[VALUES 1 STEP BEFORE]",
        "[TAB] ORBIT  [R] RESET",
        m_IsPaused == true ? "[SPACE] RESUME  [T] TRAIL" : "[SPACE] PAUSE  [T] TRAIL"
    };
}

void AstroOrbitScene::OnRender()
{
    const auto& window = m_pApplication->GetWindow();
    auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this,
        static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
    if (pCamera == nullptr)
    {
        return;
    }
    Renderer::ClearSceneTarget(0.02f, 0.03f, 0.07f, 1.0f);
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    DrawTrails();
    EndRenderScene(this);
    m_StatusText.Draw(BuildStatusLines());
}
}
