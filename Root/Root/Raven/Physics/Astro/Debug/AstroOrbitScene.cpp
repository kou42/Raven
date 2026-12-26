#include "Raven/Physics/Astro/Debug/AstroOrbitScene.h"

#include <cmath>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Astro/AstroWorld.h"
#include "Raven/Physics/Astro/CelestialBody.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/PrimitiveMeshFactory.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/RenderCommand.h"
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
    pipeline.Shader = m_Shaders.Load("AstroOrbit", "Raven/Assets/Shaders/Vertex/test.vert",
        "Raven/Assets/Shaders/Fragment/test.frag");
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    const auto createMaterial = [&](const math::Vec3& tint)
    {
        auto material = CreateRef<Material>(Pipeline::Create(pipeline));
        material->SetUniform("u_Tint", tint);
        material->SetUniform("u_Alpha", 1.0f);
        return material;
    };

    const auto creation = Renderer::IsExplicitSceneMode() == true
        ? LegacyMeshResourceCreation::Deferred
        : LegacyMeshResourceCreation::Immediate;
    CreateBodies(PrimitiveMeshFactory::CreateSphere(16, 24, creation),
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

    // 原点を画面の中央に置き、軌道面を斜め上から見下ろします。
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = math::Vec3{ 0.0f, -std::sin(CameraPitch), std::cos(CameraPitch) } * setup.m_CameraDistance;
    view.Rotation = { CameraPitch, 0.0f, 0.0f };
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
    if (Renderer::IsExplicitSceneMode() == false)
    {
        RenderCommand::SetClearColor(0.02f, 0.03f, 0.07f, 1.0f);
        RenderCommand::Clear();
    }
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    EndRenderScene(this);
}
}
