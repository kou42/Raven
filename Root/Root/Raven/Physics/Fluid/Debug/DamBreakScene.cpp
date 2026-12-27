#include "Raven/Physics/Fluid/Debug/DamBreakScene.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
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
// 実験の水槽は1.61 x 0.60 x 0.15 m、水柱は長さ0.60 m、水深0.30 mです。
// 各辺を10倍にすると同じ無次元時刻までの固定ステップ数がsqrt(10)倍になり、
// 1ステップあたりの計算量が減ります。
constexpr float TankLength = 16.1f;
constexpr float TankHeight = 6.0f;
constexpr float TankWidth = 1.5f;
constexpr float ColumnHeight = 3.0f;
constexpr float WallThickness = 0.2f;
constexpr math::Vec3 TankMinimum{ -0.5f * TankLength, 0.0f, -0.5f * TankWidth };
constexpr math::Vec3 TankMaximum{ 0.5f * TankLength, TankHeight, 0.5f * TankWidth };

// 粒子の間隔は奥行きを7等分した長さです。長さ6 mと水深3 mもちょうど割り切れます。
constexpr std::uint32_t ParticleCountX = 28u;
constexpr std::uint32_t ParticleCountY = 14u;
constexpr std::uint32_t ParticleCountZ = 7u;
constexpr float ParticleSpacing = TankWidth / static_cast<float>(ParticleCountZ);
constexpr float ParticleRadius = 0.5f * ParticleSpacing;
constexpr float WaterDensity = 1000.0f;
constexpr float Gravity = 9.81f;

constexpr float SmoothingRadius = 1.8f * ParticleSpacing;
// 数値上の音速は sqrt(500) = 22.4 m/s です。先端の速さの目安 2 sqrt(gH) = 10.8 m/s の約2倍で、
// 実際の水より大きく圧縮されます。
constexpr float PressureStiffness = 500.0f;
// SPHSolverの粘性は動粘性係数(m2/s)として働きます。実際の水より大きい値で計算を安定させています。
constexpr float KinematicViscosity = 0.15f;

// 水面を描くときの球の半径です。隣の球と重なり、すき間が見えない大きさにします。
constexpr float SurfaceParticleRadius = 0.8f * ParticleSpacing;

constexpr float BoxSize = 0.7f;
constexpr float DropHeight = 4.0f;
constexpr float CameraPitch = -0.2f;

struct BoxSetup
{
    float m_X;
    float m_Density;
    math::Vec3 m_Color;
};

// 並びはDamBreakSceneのs_LightBoxとs_HeavyBoxに対応します。
constexpr std::array<BoxSetup, 2> Boxes{{
    { 1.0f, 300.0f, { 1.0f, 0.75f, 0.3f } },
    { 4.0f, 3000.0f, { 0.55f, 0.55f, 0.6f } }
}};

ph::SPHSettings CreateSettings()
{
    ph::SPHSettings settings{};
    settings.SmoothingRadius = SmoothingRadius;
    settings.RestDensity = WaterDensity;
    settings.PressureStiffness = PressureStiffness;
    settings.Viscosity = KinematicViscosity;
    settings.Gravity = { 0.0f, -Gravity, 0.0f };
    settings.CFLFactor = 0.35f;
    settings.AccelerationTimeStepFactor = 0.2f;
    settings.MaximumSubsteps = 24u;
    settings.BoundaryEnabled = true;
    settings.BoundaryMinimum = TankMinimum;
    settings.BoundaryMaximum = TankMaximum;
    settings.BoundaryParticleRadius = ParticleRadius;
    return settings;
}

std::vector<ph::FluidParticle> CreateColumn()
{
    std::vector<ph::FluidParticle> particles;
    particles.reserve(static_cast<std::size_t>(ParticleCountX) * ParticleCountY * ParticleCountZ);
    for (std::uint32_t y = 0u; y < ParticleCountY; ++y)
    {
        for (std::uint32_t z = 0u; z < ParticleCountZ; ++z)
        {
            for (std::uint32_t x = 0u; x < ParticleCountX; ++x)
            {
                ph::FluidParticle particle{};
                particle.Position = TankMinimum + math::Vec3{ static_cast<float>(x) + 0.5f,
                    static_cast<float>(y) + 0.5f, static_cast<float>(z) + 0.5f } * ParticleSpacing;
                // 粒子1個が受け持つ体積から質量を決め、全質量を実際の水柱と一致させます。
                particle.Mass = WaterDensity * ParticleSpacing * ParticleSpacing * ParticleSpacing;
                particles.push_back(particle);
            }
        }
    }
    return particles;
}
}

DamBreakScene::DamBreakScene() = default;

DamBreakScene::DamBreakScene(Application& application)
    : m_pApplication(&application)
{
    m_Simulation.SetJobSystem(&application.GetJobSystem());
}

DamBreakScene::~DamBreakScene()
{
    // FluidWorldは登録した計算を所有しません。計算がSceneより先に破棄されるため、登録を外します。
    GetPhysicsSimulationWorld().GetFluidWorld().UnregisterSimulationParticipant(m_Simulation);
}

void DamBreakScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "Dam Break";
    pipeline.Shader = m_Shaders.Load("DamBreak", "Raven/Assets/Shaders/Vertex/test.vert",
        "Raven/Assets/Shaders/Fragment/test.frag");
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    const auto createMaterial = [&](const math::Vec3& color)
    {
        auto material = CreateRef<Material>(Pipeline::Create(pipeline));
        material->SetUniform("u_Tint", color);
        material->SetUniform("u_Alpha", 1.0f);
        return material;
    };
    // Cube Meshの頂点色は橙色です。指定した色で見えるよう、代表的な面の色で割ります。
    const auto createCubeMaterial = [&](const math::Vec3& color)
    {
        return createMaterial({ color.x / 0.9f, color.y / 0.62f, color.z / 0.34f });
    };

    const auto creation = Renderer::IsExplicitSceneMode() == true
        ? LegacyMeshResourceCreation::Deferred
        : LegacyMeshResourceCreation::Immediate;
    m_Cube = PrimitiveMeshFactory::CreateCube(creation);
    for (std::size_t index = 0u; index < s_BoxCount; ++index)
    {
        m_BoxMaterials[index] = createCubeMaterial(Boxes[index].m_Color);
    }
    CreateTank(m_Cube, createCubeMaterial({ 0.2f, 0.22f, 0.26f }), createCubeMaterial({ 0.12f, 0.14f, 0.18f }));

    m_ParticleGeometry = CreateParticleGeometry();
    m_ParticleMesh = CreateRef<Mesh>(m_ParticleGeometry, creation);
    m_Water = CreateEntity("Water Particles");
    m_Water.AddComponent<MeshRendererComponent>(
        MeshRendererComponent{ m_ParticleMesh, createMaterial({ 1.0f, 1.0f, 1.0f }) });

    CreateCamera();
    CreateSurface();
    ResetFluid();
}

void DamBreakScene::CreateSurface()
{
    if (Renderer::IsExplicitSceneMode() == true)
    {
        return;
    }
    auto surface = CreateScope<ph::FluidSurfaceRenderer>(SurfaceParticleRadius);
    if (surface->Initialize() == true)
    {
        m_Surface = std::move(surface);
        SetSurfaceVisible(true);
    }
}

void DamBreakScene::SetSurfaceVisible(bool isVisible)
{
    m_IsSurfaceVisible = isVisible && m_Surface != nullptr;
    if (static_cast<bool>(m_Water) == true)
    {
        // Meshを外したEntityは描画されません。計算に使う粒子には触れません。
        m_Water.GetComponent<MeshRendererComponent>().Mesh = m_IsSurfaceVisible == true ? nullptr : m_ParticleMesh;
    }
}

void DamBreakScene::CreateTank(const Ref<Mesh>& cube, const Ref<Material>& floorMaterial,
    const Ref<Material>& wallMaterial)
{
    const auto createWall = [&](const char* pName, const math::Vec3& position, const math::Vec3& scale,
        const Ref<Material>& material)
    {
        Entity wall = CreateEntity(pName);
        auto& transform = wall.GetComponent<TransformComponent>();
        transform.Position = position;
        transform.Scale = scale;
        ColliderComponent collider{};
        collider.HalfExtents = scale * 0.5f;
        collider.Restitution = 0.0f;
        wall.AddComponent<ColliderComponent>(collider);
        RigidBodyComponent body{};
        body.SetBodyType(BodyType::Static);
        wall.AddComponent<RigidBodyComponent>(body);
        if (cube != nullptr && material != nullptr)
        {
            wall.AddComponent<MeshRendererComponent>(MeshRendererComponent{ cube, material });
        }
    };

    constexpr float outside = 0.5f * WallThickness;
    constexpr float middle = 0.5f * TankHeight;
    createWall("Tank Floor", { 0.0f, -outside, 0.0f },
        { TankLength + 2.0f * WallThickness, WallThickness, TankWidth + 2.0f * WallThickness }, floorMaterial);
    createWall("Tank Wall -X", { TankMinimum.x - outside, middle, 0.0f },
        { WallThickness, TankHeight, TankWidth }, floorMaterial);
    createWall("Tank Wall +X", { TankMaximum.x + outside, middle, 0.0f },
        { WallThickness, TankHeight, TankWidth }, floorMaterial);
    createWall("Tank Wall -Z", { 0.0f, middle, TankMinimum.z - outside },
        { TankLength, TankHeight, WallThickness }, wallMaterial);
    // 手前の壁は中が見えるように描かず、箱を止める当たり判定だけを置きます。
    createWall("Tank Wall +Z", { 0.0f, middle, TankMaximum.z + outside },
        { TankLength, TankHeight, WallThickness }, nullptr);
}

void DamBreakScene::CreateCamera()
{
    m_Camera = CreateEntity("Dam Break Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = { 0.0f, 5.8f, 16.5f };
    view.Rotation = { CameraPitch, 0.0f, 0.0f };
}

Ref<MeshGeometry> DamBreakScene::CreateParticleGeometry()
{
    // 粒子は画面上で小さいため、分割の少ない球を使って毎フレームの転送量を抑えます。
    const Ref<MeshGeometry> sphere = PrimitiveMeshFactory::CreateSphereGeometry(4, 6);
    m_ParticleTemplate = sphere->GetVertices();
    const std::size_t particleCount = static_cast<std::size_t>(ParticleCountX) * ParticleCountY * ParticleCountZ;
    std::vector<std::uint32_t> indices;
    indices.reserve(particleCount * sphere->GetIndices().size());
    for (std::size_t particle = 0u; particle < particleCount; ++particle)
    {
        const auto offset = static_cast<std::uint32_t>(particle * m_ParticleTemplate.size());
        for (const std::uint32_t index : sphere->GetIndices())
        {
            indices.push_back(offset + index);
        }
    }
    m_ParticleVertices.resize(particleCount * m_ParticleTemplate.size());
    return CreateRef<MeshGeometry>(m_ParticleVertices, std::move(indices), GeometryUsage::Dynamic);
}

void DamBreakScene::ResetFluid()
{
    // FluidWorldは登録時の設定を借用するため、計算を作り直す前に登録を外します。
    auto& world = GetPhysicsSimulationWorld().GetFluidWorld();
    world.UnregisterSimulationParticipant(m_Simulation);

    const std::vector<ph::FluidParticle> particles = CreateColumn();
    const ph::SPHSettings settings = CreateSettings();
    m_Boundary.SetSettings(settings);
    m_Simulation.Configure({}, settings, particles, GetFixedPhysicsDeltaTime(), nullptr, {}, {}, 0.0f);
    ph::FluidCouplingBinding& binding = m_Simulation.GetCpuBinding();
    // 水槽の壁はSPHの境界として扱います。壁の当たり判定は箱のためのものです。
    binding.StaticColliderCouplingEnabled = false;
    binding.RigidBodySettings.ParticleRadius = ParticleRadius;
    binding.RigidBodySettings.DragCoefficient = 0.15f;
    binding.RigidBodySettings.PressureReactionCoefficient = 1.0f;
    binding.RigidBodySettings.BuoyancyCoefficient = 1.0f;
    world.RegisterSimulationParticipant(m_Simulation);

    SetBoxesPlaced(false);
    m_StepCount = 0u;
    m_ArrivalTime = -1.0;
    UpdateFront();
    m_IsGeometryDirty = true;
}

void DamBreakScene::SetBoxesPlaced(bool isPlaced)
{
    if (isPlaced == m_AreBoxesPlaced)
    {
        return;
    }
    m_AreBoxesPlaced = isPlaced;
    for (std::size_t index = 0u; index < s_BoxCount; ++index)
    {
        if (isPlaced == false)
        {
            DestroyEntity(m_Boxes[index]);
            m_Boxes[index] = {};
            continue;
        }
        Entity box = CreateEntity("Box");
        auto& transform = box.GetComponent<TransformComponent>();
        transform.Position = { Boxes[index].m_X, DropHeight, 0.0f };
        transform.Scale = { BoxSize, BoxSize, BoxSize };
        ColliderComponent collider{};
        collider.HalfExtents = transform.Scale * 0.5f;
        collider.Restitution = 0.0f;
        box.AddComponent<ColliderComponent>(collider);
        RigidBodyComponent body{};
        body.SetMass(Boxes[index].m_Density * BoxSize * BoxSize * BoxSize);
        // 水から受ける力は休眠の判定に含まれないため、休眠させません。
        body.AllowSleep = false;
        box.AddComponent<RigidBodyComponent>(body);
        if (m_Cube != nullptr && m_BoxMaterials[index] != nullptr)
        {
            box.AddComponent<MeshRendererComponent>(MeshRendererComponent{ m_Cube, m_BoxMaterials[index] });
        }
        m_Boxes[index] = box;
    }
}

double DamBreakScene::GetTime() const
{
    return static_cast<double>(m_StepCount) * static_cast<double>(GetFixedPhysicsDeltaTime());
}

double DamBreakScene::GetDimensionlessTime(double time) const
{
    return time * std::sqrt(static_cast<double>(Gravity) / static_cast<double>(ColumnHeight));
}

void DamBreakScene::UpdateFront()
{
    float maximum = TankMinimum.x;
    for (const ph::FluidParticle& particle : m_Simulation.GetCpuParticles())
    {
        maximum = std::max(maximum, particle.Position.x);
    }
    // 粒子の中心ではなく、粒子が受け持つ範囲の端を先端とします。
    m_Front = static_cast<double>(maximum + ParticleRadius - TankMinimum.x) / static_cast<double>(ColumnHeight);
    constexpr float tolerance = 0.01f * ParticleSpacing;
    if (m_ArrivalTime < 0.0 && maximum + ParticleRadius >= TankMaximum.x - tolerance)
    {
        m_ArrivalTime = GetTime();
    }
}

void DamBreakScene::OnEvent(Event& event)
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
    if (key.GetKeyCode() == Key::R)
    {
        ResetFluid();
    }
    if (key.GetKeyCode() == Key::Space)
    {
        m_IsPaused = m_IsPaused == false;
    }
    if (key.GetKeyCode() == Key::V)
    {
        SetSurfaceVisible(m_IsSurfaceVisible == false);
    }
    if (key.GetKeyCode() == Key::B)
    {
        SetBoxesPlaced(m_AreBoxesPlaced == false);
    }
}

bool DamBreakScene::ShouldUpdateSimulation() const
{
    return m_IsPaused == false;
}

void DamBreakScene::OnAfterPhysicsStep()
{
    ++m_StepCount;
    if (m_AreBoxesPlaced == true)
    {
        // 箱と壁に挟まれた粒子は、水と箱の計算で壁の外へ押し出されることがあります。
        // 次のステップを待たずに水槽の内側へ戻し、壁を抜けた粒が表示されないようにします。
        m_Boundary.ResolveBoundary(m_Simulation.GetCpuParticles());
    }
    UpdateFront();
    m_IsGeometryDirty = true;
}

void DamBreakScene::UpdateParticleGeometry()
{
    if (m_IsGeometryDirty == false || m_ParticleGeometry == nullptr)
    {
        return;
    }
    const auto& particles = m_Simulation.GetCpuParticles();
    if (m_ParticleVertices.size() != particles.size() * m_ParticleTemplate.size())
    {
        return;
    }
    // Shaderは照明を計算しないため、上からの光を頂点色へ含めて粒の形が分かるようにします。
    const math::Vec3 light = math::Vec3{ 0.3f, 0.8f, 0.5f }.Normalized();
    std::size_t index = 0u;
    for (const ph::FluidParticle& particle : particles)
    {
        // 速い部分ほど白くし、水の流れを見分けられるようにします。
        const float ratio = std::clamp(particle.Velocity.Length() / 8.0f, 0.0f, 1.0f);
        const math::Vec3 slow{ 0.08f, 0.35f, 0.85f };
        const math::Vec3 fast{ 0.85f, 0.95f, 1.0f };
        const math::Vec3 color = slow + (fast - slow) * ratio;
        for (const MeshVertex& source : m_ParticleTemplate)
        {
            MeshVertex& vertex = m_ParticleVertices[index];
            vertex = source;
            // 球のテンプレートは半径0.5です。
            vertex.Position = particle.Position + source.Position * ParticleSpacing;
            vertex.Color = color * (0.65f + 0.35f * math::Vec3::Dot(source.Normal, light));
            ++index;
        }
    }
    if (m_ParticleGeometry->SwapVertices(m_ParticleVertices) == true)
    {
        m_IsGeometryDirty = false;
    }
}

std::vector<std::string> DamBreakScene::BuildStatusLines() const
{
    // 最小幅320のウィンドウにも収まるよう、1行を25文字以内にします。
    const auto format = [](const char* pLabel, double value, int precision, const char* pUnit)
    {
        std::ostringstream stream;
        stream << pLabel << std::fixed << std::setprecision(precision) << value << pUnit;
        return stream.str();
    };
    return {
        "DAM BREAK",
        format("TIME: ", GetTime(), 2, " S"),
        format("SCALED TIME: ", GetDimensionlessTime(GetTime()), 2, ""),
        format("FRONT / DEPTH: ", m_Front, 2, ""),
        m_ArrivalTime >= 0.0 ? format("WALL HIT: ", m_ArrivalTime, 2, " S") : "WALL HIT: -",
        "PARTICLES: " + std::to_string(m_Simulation.GetParticleCount()),
        format("FLUID STEP: ", m_Simulation.GetLastStepMilliseconds(), 1, " MS"),
        m_IsSurfaceVisible == true
            ? (m_Surface->GetGpuMilliseconds() >= 0.0
                ? format("SURFACE GPU: ", m_Surface->GetGpuMilliseconds(), 2, " MS") : "SURFACE GPU: -")
            : (m_Surface != nullptr ? "VIEW: PARTICLES" : "VIEW: PARTICLES ONLY"),
        m_AreBoxesPlaced == true ? "[V] VIEW [B] REMOVE BOXES" : "[V] VIEW  [B] DROP BOXES",
        m_IsPaused == true ? "[SPACE] RESUME  [R] RESET" : "[SPACE] PAUSE  [R] RESET"
    };
}

void DamBreakScene::OnRender()
{
    const auto& window = m_pApplication->GetWindow();
    RenderView(static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
}

void DamBreakScene::RenderView(float width, float height)
{
    auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this, width, height);
    if (pCamera == nullptr)
    {
        return;
    }
    if (m_IsSurfaceVisible == false)
    {
        UpdateParticleGeometry();
    }
    if (Renderer::IsExplicitSceneMode() == false)
    {
        m_ParticleMesh->SyncGeometry();
        RenderCommand::SetClearColor(0.05f, 0.06f, 0.08f, 1.0f);
        RenderCommand::Clear();
    }
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    EndRenderScene(this);
    if (m_IsSurfaceVisible == true)
    {
        // 水槽と箱の深度と比べるため、Sceneの描画が終わった後に重ねます。
        m_Surface->Draw(m_Simulation.GetCpuParticles(), pCamera->GetViewMatrix(), pCamera->GetProjectionMatrix());
    }
    m_StatusText.Draw(BuildStatusLines());
}
}
