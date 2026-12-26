#include "Raven/Physics/SoftBody/Debug/SoftBodySqueezeScene.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <utility>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/Input.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/SoftBody/SoftBodyJelly.h"
#include "Raven/Physics/SoftBody/SoftBodyJellySurface.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformationInstance.h"
#include "Raven/Renderer/Mesh/Deformation/MeshDeformationSystem.h"
#include "Raven/Renderer/Mesh/Deformation/SoftBodyJellyMeshDeformer.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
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
constexpr float BallDiameter = 1.0f;
constexpr uint32_t BallCells = 5u;
constexpr float DistanceCompliance = 1.0e-3f;
constexpr float VolumeCompliance = 1.0e-9f;
constexpr float BallStartZ = 1.6f;

constexpr float PillarRadius = 0.5f;
constexpr float PillarHeight = 1.6f;
constexpr float PillarThickness = 0.06f;
constexpr float Gap = 0.36f;
constexpr float PillarCenterX = PillarRadius + Gap * 0.5f;
// 上端の半球に球が触れないよう、当たり判定の線分は見た目の柱より上まで延ばします。
constexpr float PillarColliderTop = 4.0f;

constexpr float RoomHalfSize = 3.0f;
constexpr float WallHeight = 0.5f;
constexpr float WallThickness = 0.1f;

// 接触は頂点だけで判定するため、頂点の間の面が柱へ入り込まないように余白を広めに取ります。
constexpr float ContactMargin = 0.03f;
// 余白は床と壁にも効きます。平らな面は入り込まないため、余白の分だけ奥へずらして浮いて見えるのを防ぎます。
constexpr float FlatContactMargin = 0.005f;
constexpr float FlatOffset = FlatContactMargin - ContactMargin;

constexpr float PushAcceleration = 30.0f;
// 接触に摩擦がないため、平均速度に比例する抵抗で止めます。押し続けた場合の速度の上限も決まります。
constexpr float RollingResistance = 5.0f;

constexpr unsigned int MeasurementFrames = 120u;

// 上下が開いた、厚みのある円筒です。原点を底面の中心とします。
Ref<MeshGeometry> CreateHollowCylinder(float outerRadius, float thickness, float height)
{
    constexpr uint32_t segments = 48u;
    const float innerRadius = outerRadius - thickness;
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;

    // Shaderは照明を計算しないため、面の向きに応じた明るさを頂点色へ書き込みます。
    const auto addStrip = [&](float radiusA, float heightA, float radiusB, float heightB, bool isRing, float side)
    {
        const uint32_t base = static_cast<uint32_t>(vertices.size());
        for (uint32_t segment = 0u; segment <= segments; ++segment)
        {
            const float angle = 6.2831853f * static_cast<float>(segment) / static_cast<float>(segments);
            const float cosine = std::cos(angle);
            const float sine = std::sin(angle);
            const math::Vec3 normal = isRing == true
                ? math::Vec3{ 0.0f, 1.0f, 0.0f }
                : math::Vec3{ cosine * side, 0.0f, sine * side };
            const float brightness = isRing == true
                ? 1.0f
                : 0.72f + 0.12f * normal.x + 0.10f * normal.z;
            const math::Vec3 color{ brightness, brightness, brightness };
            vertices.push_back({ { cosine * radiusA, heightA, sine * radiusA }, color, {}, normal });
            vertices.push_back({ { cosine * radiusB, heightB, sine * radiusB }, color, {}, normal });
        }
        for (uint32_t segment = 0u; segment < segments; ++segment)
        {
            const uint32_t first = base + segment * 2u;
            indices.insert(indices.end(), { first, first + 1u, first + 2u, first + 2u, first + 1u, first + 3u });
        }
    };
    addStrip(outerRadius, 0.0f, outerRadius, height, false, 1.0f);
    addStrip(innerRadius, 0.0f, innerRadius, height, false, -1.0f);
    addStrip(innerRadius, height, outerRadius, height, true, 1.0f);
    return CreateRef<MeshGeometry>(std::move(vertices), std::move(indices));
}

// 変形と回転を見分けられるよう、初期位置の向きと市松の明暗を頂点色へ割り当てます。
std::vector<math::Vec3> CreateBallColors(const ph::SoftBodySolver& solver, const ph::SoftBodyJelly& jelly)
{
    std::vector<math::Vec3> colors(solver.GetParticles().size());
    for (uint32_t z = 0u; z <= jelly.CellsZ; ++z)
    {
        for (uint32_t y = 0u; y <= jelly.CellsY; ++y)
        {
            for (uint32_t x = 0u; x <= jelly.CellsX; ++x)
            {
                const uint32_t index = jelly.GetParticleIndex(x, y, z);
                const math::Vec3 direction = solver.GetParticles()[index].Position * (2.0f / BallDiameter);
                const math::Vec3 color{
                    0.55f + 0.30f * direction.x,
                    0.65f + 0.25f * direction.y,
                    0.55f + 0.30f * direction.z
                };
                colors[index] = color * ((x + y + z) % 2u == 0u ? 1.0f : 0.55f);
            }
        }
    }
    return colors;
}
}

SoftBodySqueezeScene::SoftBodySqueezeScene() = default;
SoftBodySqueezeScene::~SoftBodySqueezeScene() = default;

SoftBodySqueezeScene::SoftBodySqueezeScene(Application& application)
    : m_pApplication(&application)
{
}

void SoftBodySqueezeScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "SoftBody Squeeze";
    pipeline.Shader = m_Shaders.Load("SoftBodySqueeze", "Raven/Assets/Shaders/Vertex/test.vert",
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

    CreateRoom(createMaterial({ 0.62f, 0.64f, 0.68f }), createMaterial({ 0.95f, 0.95f, 0.98f }));
    CreateBall(createMaterial({ 1.0f, 1.0f, 1.0f }));
}

void SoftBodySqueezeScene::CreateRoom(const Ref<Material>& floorMaterial, const Ref<Material>& pillarMaterial)
{
    // 見た目だけのEntityです。球との接触はCreateBall()でSolverへ直接登録します。
    const auto addMesh = [&](const char* name, const Ref<Mesh>& mesh, const Ref<Material>& material,
        const math::Vec3& position, const math::Vec3& scale)
    {
        Entity entity = CreateEntity(name);
        auto& transform = entity.GetComponent<TransformComponent>();
        transform.Position = position;
        transform.Scale = scale;
        entity.AddComponent<MeshRendererComponent>(MeshRendererComponent{ mesh, material });
    };

    // Materialを渡さないのはSelf Testだけです。描画Resourceなしで物理と操作を確認します。
    if (floorMaterial != nullptr && pillarMaterial != nullptr)
    {
        const auto creation = Renderer::IsExplicitSceneMode() == true
            ? LegacyMeshResourceCreation::Deferred
            : LegacyMeshResourceCreation::Immediate;
        m_Cube = PrimitiveMeshFactory::CreateCube(creation);
        const float width = 2.0f * RoomHalfSize;
        const float wallCenter = RoomHalfSize + WallThickness * 0.5f;
        addMesh("Floor", m_Cube, floorMaterial, { 0.0f, -0.05f, 0.0f }, { width, 0.1f, width });
        for (const float side : { -1.0f, 1.0f })
        {
            addMesh("Wall", m_Cube, pillarMaterial, { side * wallCenter, WallHeight * 0.5f, 0.0f },
                { WallThickness, WallHeight, width });
            addMesh("Wall", m_Cube, pillarMaterial, { 0.0f, WallHeight * 0.5f, side * wallCenter },
                { width, WallHeight, WallThickness });
        }

        const auto pillar = CreateRef<Mesh>(
            CreateHollowCylinder(PillarRadius, PillarThickness, PillarHeight), creation);
        addMesh("Left Pillar", pillar, pillarMaterial, { -PillarCenterX, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f });
        addMesh("Right Pillar", pillar, pillarMaterial, { PillarCenterX, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f });
    }

    m_Camera = CreateEntity("Squeeze Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    m_IsTopView = true;
    ToggleView();
}

void SoftBodySqueezeScene::CreateBall(const Ref<Material>& material)
{
    ph::SoftBodyJellySettings settings{};
    settings.CellsX = BallCells;
    settings.CellsY = BallCells;
    settings.CellsZ = BallCells;
    settings.Width = BallDiameter;
    settings.Height = BallDiameter;
    settings.Depth = BallDiameter;
    settings.DistanceCompliance = DistanceCompliance;
    settings.VolumeCompliance = VolumeCompliance;
    settings.m_Shape = ph::SoftBodyJellyShape::Ellipsoid;

    auto deformer = CreateScope<SoftBodyJellyMeshDeformer>(settings);
    m_pBallDeformer = deformer.get();
    ph::SoftBodySolver& solver = deformer->GetSolver();
    solver.GetSettings().CollisionThickness = ContactMargin;
    m_RestVolume = ph::ComputeSoftBodyJellyVolume(solver, deformer->GetJelly());
    deformer->SetParticleColors(CreateBallColors(solver, deformer->GetJelly()));

    const math::Vec3 start{ 0.0f, BallDiameter * 0.5f + FlatContactMargin, BallStartZ };
    for (ph::SoftBodyParticle& particle : solver.GetParticles())
    {
        particle.Position += start;
        particle.PreviousPosition = particle.Position;
    }
    m_InitialParticles = solver.GetParticles();

    solver.AddPlaneCollider({ 0.0f, 1.0f, 0.0f }, FlatOffset);
    solver.AddPlaneCollider({ 1.0f, 0.0f, 0.0f }, FlatOffset - RoomHalfSize);
    solver.AddPlaneCollider({ -1.0f, 0.0f, 0.0f }, FlatOffset - RoomHalfSize);
    solver.AddPlaneCollider({ 0.0f, 0.0f, 1.0f }, FlatOffset - RoomHalfSize);
    solver.AddPlaneCollider({ 0.0f, 0.0f, -1.0f }, FlatOffset - RoomHalfSize);
    for (const float side : { -1.0f, 1.0f })
    {
        // 両端の半球は床下と柱の上にあるため、球が触れる範囲は円柱の側面と同じです。
        solver.AddCapsuleCollider(
            { side * PillarCenterX, -1.0f, 0.0f },
            { side * PillarCenterX, PillarColliderTop, 0.0f },
            PillarRadius);
    }

    // Self TestではGPU Resourceを作らず、CPU Geometryだけで同じ更新経路を通します。
    const auto creation = material == nullptr || Renderer::IsExplicitSceneMode() == true
        ? LegacyMeshResourceCreation::Deferred
        : LegacyMeshResourceCreation::Immediate;
    const auto mesh = CreateRef<Mesh>(deformer->CreateGeometry(), creation);
    m_BallInstance = CreateRef<MeshDeformationInstance>(mesh, std::move(deformer));

    m_Ball = CreateEntity("Soft Ball");
    if (material != nullptr)
    {
        m_Ball.AddComponent<MeshRendererComponent>(MeshRendererComponent{ mesh, material });
    }
    m_Ball.AddComponent<MeshDeformationComponent>(MeshDeformationComponent{ m_BallInstance, true });
}

void SoftBodySqueezeScene::ResetBall()
{
    ph::SoftBodySolver& solver = m_pBallDeformer->GetSolver();
    solver.GetParticles() = m_InitialParticles;
    solver.SetExternalAcceleration({});
    m_PushDirection = {};
    m_Side = 1;
    m_HasEnteredGap = false;
    m_PassCount = 0;
    m_Measurement.reset();
}

void SoftBodySqueezeScene::ToggleView()
{
    m_IsTopView = m_IsTopView == false;
    auto& transform = m_Camera.GetComponent<TransformComponent>();
    // どちらの視点も画面の右が+X、上が-Zになるため、入力方向は共通です。
    transform.Position = m_IsTopView == true ? math::Vec3{ 0.0f, 8.0f, 0.0f } : math::Vec3{ 0.0f, 4.6f, 5.0f };
    transform.Rotation = { m_IsTopView == true ? -1.5707963f : -0.74f, 0.0f, 0.0f };
}

void SoftBodySqueezeScene::OnEvent(Event& event)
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
        ToggleView();
    }
    if (key.GetKeyCode() == Key::R)
    {
        ResetBall();
    }
    if (key.GetKeyCode() == Key::P)
    {
        m_Measurement = Measurement{};
    }
}

void SoftBodySqueezeScene::OnUpdateGame(float dt)
{
    // ApplicationなしのSelf Testでは、m_PushDirectionを直接設定します。
    if (m_pApplication != nullptr)
    {
        m_PushDirection = {};
        m_PushDirection.x += Input::IsKeyPressed(Key::D) == true ? 1.0f : 0.0f;
        m_PushDirection.x -= Input::IsKeyPressed(Key::A) == true ? 1.0f : 0.0f;
        m_PushDirection.z += Input::IsKeyPressed(Key::S) == true ? 1.0f : 0.0f;
        m_PushDirection.z -= Input::IsKeyPressed(Key::W) == true ? 1.0f : 0.0f;
        if (m_PushDirection.LengthSq() > 1.0f)
        {
            m_PushDirection.Normalize();
        }
    }

    // SoftBodyの登録は毎フレーム作り直されるため、物理更新より前に呼びます。
    MeshDeformationSystem::Update(*this, dt);
}

math::Vec3 SoftBodySqueezeScene::ComputeAverageVelocity() const
{
    // 全Particleの質量が等しいため、単純平均が重心の速度になります。
    math::Vec3 velocity{};
    const auto& particles = m_pBallDeformer->GetSolver().GetParticles();
    for (const ph::SoftBodyParticle& particle : particles)
    {
        velocity += particle.Velocity;
    }
    return velocity / static_cast<float>(particles.size());
}

void SoftBodySqueezeScene::OnBeforePhysicsStep()
{
    const math::Vec3 velocity = ComputeAverageVelocity();
    m_pBallDeformer->GetSolver().SetExternalAcceleration(
        m_PushDirection * PushAcceleration
        - math::Vec3{ velocity.x, 0.0f, velocity.z } * RollingResistance);

    if (m_Measurement.has_value() == true)
    {
        m_Measurement->m_StepStart = std::chrono::steady_clock::now();
    }
}

void SoftBodySqueezeScene::OnAfterPhysicsStep()
{
    if (m_Measurement.has_value() == true)
    {
        // 検証用の体積とめり込みの計算は、時間の計測に含めません。
        const auto elapsed = std::chrono::steady_clock::now() - m_Measurement->m_StepStart;
        const double milliseconds = std::chrono::duration<double, std::milli>(elapsed).count();
        m_Measurement->m_StepMilliseconds += milliseconds;
        m_Measurement->m_PeakStepMilliseconds = std::max(m_Measurement->m_PeakStepMilliseconds, milliseconds);
        ++m_Measurement->m_Steps;

        const ph::SoftBodySolver& solver = m_pBallDeformer->GetSolver();
        m_Measurement->m_MinimumVolume = std::min(m_Measurement->m_MinimumVolume,
            ph::ComputeSoftBodyJellyVolume(solver, m_pBallDeformer->GetJelly()) / m_RestVolume);
        m_Measurement->m_MaximumPenetration = std::max(m_Measurement->m_MaximumPenetration,
            ph::ComputeSoftBodySurfacePenetration(solver, m_pBallDeformer->GetSurface()));
    }
    UpdatePassCount();
}

void SoftBodySqueezeScene::UpdatePassCount()
{
    const auto& particles = m_pBallDeformer->GetSolver().GetParticles();
    float minimum = particles[0].Position.z;
    float maximum = minimum;
    bool isInGap = false;
    for (const ph::SoftBodyParticle& particle : particles)
    {
        minimum = std::min(minimum, particle.Position.z);
        maximum = std::max(maximum, particle.Position.z);
        isInGap = isInGap || (std::abs(particle.Position.z) < PillarRadius * 0.5f
            && std::abs(particle.Position.x) < PillarCenterX);
    }

    // 柱の外側を回り込んだ移動を数えないよう、隙間へ入った場合だけ反対側への到達を待ちます。
    m_HasEnteredGap = m_HasEnteredGap || isInGap;
    const int side = minimum > PillarRadius ? 1 : (maximum < -PillarRadius ? -1 : 0);
    if (side == 0)
    {
        return;
    }
    if (side != m_Side && m_HasEnteredGap == true)
    {
        ++m_PassCount;
    }
    m_Side = side;
    m_HasEnteredGap = false;
}

void SoftBodySqueezeScene::OnRender()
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
        RenderCommand::SetClearColor(0.1f, 0.14f, 0.22f, 1.0f);
        RenderCommand::Clear();
    }
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    EndRenderScene(this);

    if (m_Measurement.has_value() == true && ++m_Measurement->m_Frames == MeasurementFrames)
    {
        PrintMeasurement();
        m_Measurement.reset();
    }
}

void SoftBodySqueezeScene::PrintMeasurement()
{
    const Measurement& measurement = *m_Measurement;
    std::cout << "SoftBody squeeze passes=" << m_PassCount
        << " steps=" << measurement.m_Steps
        << " stepMs=" << measurement.m_StepMilliseconds / std::max(1u, measurement.m_Steps)
        << " peakStepMs=" << measurement.m_PeakStepMilliseconds
        << " minimumVolume=" << measurement.m_MinimumVolume
        << " maximumPenetration=" << measurement.m_MaximumPenetration << std::endl;
}
}
