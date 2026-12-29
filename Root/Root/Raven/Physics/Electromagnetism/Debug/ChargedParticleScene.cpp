#include "Raven/Physics/Electromagnetism/Debug/ChargedParticleScene.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numbers>
#include <sstream>
#include <utility>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Electromagnetism/ElectricCharge.h"
#include "Raven/Renderer/Material/Material.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/Mesh/PrimitiveMeshFactory.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/SceneCameraSystem.h"

namespace Raven
{
namespace
{
constexpr float StartRadius = 4.0f;
constexpr float Speed = 2.0f;
// 出発点での旋回の角速度です。旋回半径は 2 / 8 = 0.25 で、出発点の半径より十分に小さくなります。
constexpr float AngularSpeed = 8.0f;
constexpr float PlanetRadius = 1.0f;
constexpr float ParticleRadius = 0.12f;
constexpr float TrailPointSize = 0.05f;
constexpr float CameraPitch = -0.35f;
constexpr float CameraDistance = 12.5f;

struct ParticleSetup
{
    double m_Charge;
    // 初速と磁場の間の角度(度)です。小さいほど高い緯度まで進みます。
    float m_PitchDegrees;
    // 出発点の経度(度)です。
    float m_LongitudeDegrees;
    math::Vec3 m_Color;
};

constexpr std::array<ParticleSetup, 3> Particles{{
    { 1.0, 35.0f, 90.0f, { 1.0f, 0.3f, 0.2f } },
    { 1.0, 60.0f, 210.0f, { 1.0f, 0.75f, 0.25f } },
    { -1.0, 50.0f, 330.0f, { 0.35f, 0.65f, 1.0f } }
}};

float ToRadians(float degrees)
{
    return degrees * std::numbers::pi_v<float> / 180.0f;
}

double GetLongitude(const math::Vec3& position)
{
    return std::atan2(static_cast<double>(position.z), static_cast<double>(position.x));
}

// 質量と電荷の大きさを1とすると、旋回の角速度は磁束密度と一致します。
// 赤道での強さ B = 1e-7 m / r^3 から双極子モーメントを決め、赤道の磁場を+Y方向へ向けます。
math::Vec3 GetDipoleMoment()
{
    return { 0.0f, -AngularSpeed * StartRadius * StartRadius * StartRadius * 1.0e7f, 0.0f };
}
}

ChargedParticleScene::ChargedParticleScene()
    : m_Field({}, GetDipoleMoment(), PlanetRadius)
{
}

ChargedParticleScene::ChargedParticleScene(Application& application)
    : ChargedParticleScene()
{
    m_pApplication = &application;
}

ChargedParticleScene::~ChargedParticleScene()
{
    // 磁場はSceneの基底部分より先に破棄されるため、参照を外します。
    GetPhysicsSimulationWorld().GetElectromagneticSystem().UnregisterMagneticField(m_Field);
}

void ChargedParticleScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "Charged Particle";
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

    const Ref<Mesh> sphere = PrimitiveMeshFactory::CreateSphere(12, 18);

    Entity planet = CreateEntity("Dipole");
    const float diameter = PlanetRadius * 2.0f;
    planet.GetComponent<TransformComponent>().Scale = { diameter, diameter, diameter };
    planet.AddComponent<MeshRendererComponent>(
        MeshRendererComponent{ sphere, createMaterial({ 0.3f, 0.45f, 0.4f }) });
    Entity lines = CreateEntity("Magnetic Field Lines");
    lines.AddComponent<MeshRendererComponent>(MeshRendererComponent{
        CreateRef<Mesh>(CreateFieldLineGeometry()), createMaterial({ 0.25f, 0.32f, 0.42f }) });

    std::array<Ref<Material>, s_ParticleCount> materials;
    for (std::size_t index = 0u; index < s_ParticleCount; ++index)
    {
        materials[index] = createMaterial(Particles[index].m_Color);
    }
    CreateCamera();
    CreateParticles(sphere, materials);
}

void ChargedParticleScene::CreateParticles(
    const Ref<Mesh>& mesh, const std::array<Ref<Material>, s_ParticleCount>& materials)
{
    auto& system = GetPhysicsSimulationWorld().GetElectromagneticSystem();
    system.RegisterMagneticField(m_Field);
    // 無次元の電荷にSI単位のクーロン定数を掛けると磁気力より桁違いに大きくなるため、無効にします。
    ph::CoulombForceSettings coulomb{};
    coulomb.CoulombConstant = 0.0;
    system.SetCoulombForceSettings(coulomb);

    for (std::size_t index = 0u; index < s_ParticleCount; ++index)
    {
        Entity entity = CreateEntity("Charged Particle");
        entity.AddComponent<RigidBodyComponent>(RigidBodyComponent{});
        ph::ElectricChargeComponent charge{};
        charge.ChargeCoulombs = Particles[index].m_Charge;
        entity.AddComponent<ph::ElectricChargeComponent>(charge);
        // 力を積分する対象はColliderを持つEntityだけです。Triggerにして接触の力を受けないようにします。
        ColliderComponent collider{};
        collider.Type = ColliderType::Sphere;
        collider.Radius = ParticleRadius;
        collider.IsTrigger = true;
        entity.AddComponent<ColliderComponent>(collider);
        if (mesh != nullptr && materials[index] != nullptr)
        {
            entity.AddComponent<MeshRendererComponent>(MeshRendererComponent{ mesh, materials[index] });
        }
        m_Particles[index] = entity;
    }
    ResetParticles(ph::MagneticForceMode::Boris);
}

void ChargedParticleScene::CreateCamera()
{
    m_Camera = CreateEntity("Charged Particle Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = math::Vec3{ 0.0f, -std::sin(CameraPitch), std::cos(CameraPitch) } * CameraDistance;
    view.Rotation = { CameraPitch, 0.0f, 0.0f };
}

Ref<MeshGeometry> ChargedParticleScene::CreateFieldLineGeometry() const
{
    // 双極子の磁力線は r = L cos^2(緯度) です。出発点と同じLの線を、細い三角柱としてつなぎます。
    constexpr std::uint32_t lineCount = 12u;
    constexpr std::uint32_t segmentCount = 48u;
    constexpr std::uint32_t sideCount = 3u;
    constexpr float thickness = 0.012f;
    const float maximumLatitude = std::acos(std::sqrt(PlanetRadius / StartRadius));

    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    for (std::uint32_t line = 0u; line < lineCount; ++line)
    {
        const float longitude = 2.0f * std::numbers::pi_v<float> * static_cast<float>(line) / lineCount;
        const math::Vec3 outward{ std::cos(longitude), 0.0f, std::sin(longitude) };
        const math::Vec3 sideways{ -outward.z, 0.0f, outward.x };
        for (std::uint32_t segment = 0u; segment <= segmentCount; ++segment)
        {
            const float latitude = maximumLatitude
                * (2.0f * static_cast<float>(segment) / static_cast<float>(segmentCount) - 1.0f);
            const float cosine = std::cos(latitude);
            const math::Vec3 radial = outward * cosine + math::Vec3{ 0.0f, std::sin(latitude), 0.0f };
            const math::Vec3 center = radial * (StartRadius * cosine * cosine);
            for (std::uint32_t side = 0u; side < sideCount; ++side)
            {
                const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(side) / sideCount;
                MeshVertex vertex{};
                vertex.Normal = radial * std::cos(angle) + sideways * std::sin(angle);
                vertex.Position = center + vertex.Normal * thickness;
                vertices.push_back(vertex);
                if (segment == segmentCount)
                {
                    continue;
                }
                const std::uint32_t start = (line * (segmentCount + 1u) + segment) * sideCount;
                const std::uint32_t next = (side + 1u) % sideCount;
                for (const std::uint32_t offset : { side, next, side + sideCount, next, next + sideCount, side + sideCount })
                {
                    indices.push_back(start + offset);
                }
            }
        }
    }
    return CreateRef<MeshGeometry>(std::move(vertices), std::move(indices));
}

void ChargedParticleScene::ResetParticles(ph::MagneticForceMode mode)
{
    m_Mode = mode;
    GetPhysicsSimulationWorld().GetElectromagneticSystem().SetMagneticForceMode(mode);
    m_StepCount = 0u;
    m_MaximumSpeedChange = 0.0;
    m_Trail.Clear();
    for (std::size_t index = 0u; index < s_ParticleCount; ++index)
    {
        const ParticleSetup& setup = Particles[index];
        const float longitude = ToRadians(setup.m_LongitudeDegrees);
        const float pitch = ToRadians(setup.m_PitchDegrees);
        const math::Vec3 outward{ std::cos(longitude), 0.0f, std::sin(longitude) };

        TransformComponent transform{};
        transform.Position = outward * StartRadius;
        const float diameter = ParticleRadius * 2.0f;
        transform.Scale = { diameter, diameter, diameter };
        m_Particles[index].GetComponent<TransformComponent>() = transform;

        // 重力、減衰、休眠は速さを変えるため無効にします。
        RigidBodyComponent body{};
        body.SetMass(1.0f);
        body.LinearVelocity = (outward * std::sin(pitch) + math::Vec3{ 0.0f, std::cos(pitch), 0.0f }) * Speed;
        body.UseGravity = false;
        body.LinearDamping = 0.0f;
        body.AngularDamping = 0.0f;
        body.AllowSleep = false;
        m_Particles[index].GetComponent<RigidBodyComponent>() = body;

        m_States[index] = {};
        m_States[index].m_LastAngle = GetLongitude(transform.Position);
    }
}

std::array<math::Vec3, ChargedParticleScene::s_ParticleCount> ChargedParticleScene::GetPositions() const
{
    std::array<math::Vec3, s_ParticleCount> positions;
    for (std::size_t index = 0u; index < s_ParticleCount; ++index)
    {
        positions[index] = m_Particles[index].GetComponent<TransformComponent>().Position;
    }
    return positions;
}

class ChargedParticleScene::RewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<RewindState>(*this); }
    std::size_t GetAllocatedBytes() const override
    {
        return sizeof(RewindState) + s_ParticleCount * s_TrailCapacity * sizeof(math::Vec3);
    }

    ph::MagneticForceMode Mode = ph::MagneticForceMode::Boris;
    std::array<ParticleState, s_ParticleCount> States{};
    std::uint64_t StepCount = 0u;
    double MaximumSpeedChange = 0.0;
    ph::DebugTrail Trail{ s_ParticleCount, s_TrailCapacity };
};

std::unique_ptr<SceneRewindState> ChargedParticleScene::CreateRewindState() const
{
    return std::make_unique<RewindState>();
}

void ChargedParticleScene::CaptureRewindState(SceneRewindState& state) const
{
    RewindState& destination = static_cast<RewindState&>(state);
    destination.Mode = m_Mode;
    destination.States = m_States;
    destination.StepCount = m_StepCount;
    destination.MaximumSpeedChange = m_MaximumSpeedChange;
    destination.Trail = m_Trail;
}

bool ChargedParticleScene::CanRestoreRewindState(const SceneRewindState& state) const
{
    // 磁気力の計算方法は設定なので過去へ戻りません。切り替える前へ戻すと、違う方法で再計算することになります。
    return static_cast<const RewindState&>(state).Mode == m_Mode;
}

void ChargedParticleScene::RestoreRewindState(SceneRewindState& state) noexcept
{
    RewindState& source = static_cast<RewindState&>(state);
    m_States = source.States;
    m_StepCount = source.StepCount;
    m_MaximumSpeedChange = source.MaximumSpeedChange;
    std::swap(m_Trail, source.Trail);
}

void ChargedParticleScene::OnEvent(Event& event)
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
    if (key.GetKeyCode() == Key::M)
    {
        ResetParticles(m_Mode == ph::MagneticForceMode::Boris
            ? ph::MagneticForceMode::StepStartVelocity : ph::MagneticForceMode::Boris);
    }
    if (key.GetKeyCode() == Key::R)
    {
        ResetParticles(m_Mode);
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

bool ChargedParticleScene::ShouldUpdateSimulation() const
{
    return m_IsPaused == false;
}

void ChargedParticleScene::OnAfterPhysicsStep()
{
    ++m_StepCount;
    const auto positions = GetPositions();
    for (std::size_t index = 0u; index < s_ParticleCount; ++index)
    {
        ParticleState& state = m_States[index];
        const math::Vec3& position = positions[index];
        if (position.y != 0.0f)
        {
            if (position.y * state.m_LastHeight < 0.0f)
            {
                ++state.m_Crossings;
            }
            state.m_LastHeight = position.y;
        }
        // 180度の境目をまたいでも、1ステップの小さな変化だけを積算します。
        const double angle = GetLongitude(position);
        state.m_Drift += std::remainder(angle - state.m_LastAngle, 2.0 * std::numbers::pi);
        state.m_LastAngle = angle;

        const math::Vec3& velocity = m_Particles[index].GetComponent<RigidBodyComponent>().LinearVelocity;
        const double speed = std::sqrt(static_cast<double>(velocity.LengthSq()));
        m_MaximumSpeedChange = std::max(m_MaximumSpeedChange, std::abs(speed / Speed - 1.0));
    }
    // 表示を切っている間も記録し、再表示した時に途切れた軌跡にならないようにします。
    if (m_StepCount % s_TrailIntervalSteps == 0u)
    {
        m_Trail.Record(positions);
    }
}

void ChargedParticleScene::DrawTrails()
{
    if (m_IsTrailVisible == false)
    {
        return;
    }
    for (std::size_t index = 0u; index < s_ParticleCount; ++index)
    {
        // Explicit BackendはEntityが持つMeshだけをGPUへ用意するため、粒子のMeshとMaterialを共用します。
        const auto& renderer = m_Particles[index].GetComponent<MeshRendererComponent>();
        m_Trail.Draw(index, renderer.Mesh, renderer.Material, TrailPointSize);
    }
}

std::vector<std::string> ChargedParticleScene::BuildStatusLines() const
{
    // 最小幅320のウィンドウにも収まるよう、1行を25文字以内にします。
    std::ostringstream time;
    std::ostringstream speed;
    std::ostringstream crossings;
    std::ostringstream drift;
    time << std::fixed << std::setprecision(2) << "TIME: "
        << static_cast<double>(m_StepCount) * GetFixedPhysicsDeltaTime() << " S";
    // 従来の方法では速さが増え続けるため、桁が増えても行に収まる上限で止めます。
    speed << std::fixed << std::setprecision(7) << "SPEED DIFF: " << std::min(m_MaximumSpeedChange, 9999.0);
    crossings << "CROSSINGS:";
    drift << std::fixed << std::setprecision(0) << "DRIFT DEG:";
    for (const ParticleState& state : m_States)
    {
        crossings << ' ' << state.m_Crossings;
        drift << ' ' << std::clamp(state.m_Drift * 180.0 / std::numbers::pi, -999.0, 9999.0);
    }
    return {
        "CHARGED PARTICLES",
        m_Mode == ph::MagneticForceMode::Boris ? "METHOD: BORIS" : "METHOD: STEP START",
        time.str(),
        speed.str(),
        crossings.str(),
        drift.str(),
        "[M] METHOD  [R] RESET",
        m_IsPaused == true ? "[SPACE] RESUME  [T] TRAIL" : "[SPACE] PAUSE  [T] TRAIL"
    };
}

void ChargedParticleScene::OnRender()
{
    const auto& window = m_pApplication->GetWindow();
    auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this,
        static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
    if (pCamera == nullptr)
    {
        return;
    }
    Renderer::ClearSceneTarget(0.02f, 0.03f, 0.06f, 1.0f);
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    DrawTrails();
    EndRenderScene(this);
    m_StatusText.Draw(BuildStatusLines());
}
}
