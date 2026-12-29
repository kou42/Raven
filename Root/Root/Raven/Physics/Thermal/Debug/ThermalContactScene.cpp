#include "Raven/Physics/Thermal/Debug/ThermalContactScene.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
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
struct BodySetup
{
    math::Vec3 m_Position{};
    math::Vec3 m_HalfExtents{};
    float m_ConductionDistance = 0.1f;
    ph::ThermalBody m_Thermal{};
};

constexpr float LiftHeight = 1.0f;
constexpr float CameraPitch = -0.35f;
constexpr float ColdColorTemperature = 250.0f;
constexpr float HotColorTemperature = 500.0f;
// 完全に融けた氷の見た目の高さです。0にすると見えなくなるため、薄い板として残します。
constexpr float MeltedHeightRatio = 0.25f;

// 比熱、熱伝導率、融点、融解潜熱は鉄と氷(水)のおおよその値です。
// 質量、接触面積、伝導距離は、変化が数十秒で終わるように選んだ値で、表示する箱の大きさとは対応しません。
ph::ThermalBody CreateIron(float mass, float temperature)
{
    ph::ThermalBody body{};
    body.Mass = mass;
    body.Temperature = temperature;
    body.Material.SpecificHeatCapacity = 450.0f;
    body.Material.ThermalConductivity = 80.0f;
    return body;
}

ph::ThermalBody CreateIce()
{
    ph::ThermalBody body{};
    body.Mass = 0.5f;
    body.Temperature = 253.15f;
    body.Material.SpecificHeatCapacity = 2100.0f;
    body.Material.ThermalConductivity = 2.2f;
    body.PhaseChangeTemperature = 273.15f;
    body.LatentHeatOfFusion = 334000.0f;
    body.LiquidSpecificHeatCapacity = 4186.0f;
    return body;
}

constexpr float ContactAreaPerPoint = 0.025f;

// 並びはThermalContactSceneのs_HotBoxからs_Plateに対応します。
// 熱容量に差を付け、左の平衡温度が単純な平均と異なるようにします。
std::array<BodySetup, 4> CreateSetup()
{
    return {{
        { { -1.3f, 1.5f, 0.0f }, { 0.5f, 0.5f, 0.5f }, 0.1f, CreateIron(2.0f, 500.0f) },
        { { -1.3f, 0.5f, 0.0f }, { 0.5f, 0.5f, 0.5f }, 0.1f, CreateIron(4.0f, 280.0f) },
        { { 1.3f, 0.8f, 0.0f }, { 0.5f, 0.5f, 0.5f }, 0.01f, CreateIce() },
        { { 1.3f, 0.15f, 0.0f }, { 0.8f, 0.15f, 0.8f }, 0.01f, CreateIron(4.0f, 500.0f) }
    }};
}

math::Vec3 Mix(const math::Vec3& a, const math::Vec3& b, float ratio)
{
    return a + (b - a) * ratio;
}

math::Vec3 GetTemperatureColor(float temperature)
{
    const float ratio = std::clamp(
        (temperature - ColdColorTemperature) / (HotColorTemperature - ColdColorTemperature), 0.0f, 1.0f);
    const math::Vec3 cold{ 0.15f, 0.35f, 1.0f };
    const math::Vec3 middle{ 0.85f, 0.8f, 0.6f };
    const math::Vec3 hot{ 1.0f, 0.2f, 0.05f };
    return ratio < 0.5f ? Mix(cold, middle, ratio * 2.0f) : Mix(middle, hot, ratio * 2.0f - 1.0f);
}
}

ThermalContactScene::ThermalContactScene() = default;
ThermalContactScene::~ThermalContactScene() = default;

ThermalContactScene::ThermalContactScene(Application& application)
    : m_pApplication(&application)
{
}

void ThermalContactScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "Thermal Contact";
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    const auto createMaterial = [&]()
    {
        auto material = CreateRef<Material>(Renderer::CreateUnlitScenePipeline(pipeline));
        material->SetUniform("u_Alpha", 1.0f);
        return material;
    };
    for (Ref<Material>& material : m_Materials)
    {
        material = createMaterial();
    }
    const Ref<Material> floorMaterial = createMaterial();
    floorMaterial->SetUniform("u_Tint", math::Vec3{ 0.3f, 0.45f, 0.8f });

    CreateBodies(PrimitiveMeshFactory::CreateCube(), floorMaterial);
}

void ThermalContactScene::CreateBodies(const Ref<Mesh>& cube, const Ref<Material>& floorMaterial)
{
    m_Cube = cube;

    // 床はThermalBodyを持たないため、物体から熱を受け取りません。
    Entity floor = CreateEntity("Floor");
    auto& floorTransform = floor.GetComponent<TransformComponent>();
    floorTransform.Position = { 0.0f, -0.25f, 0.0f };
    floorTransform.Scale = { 6.0f, 0.5f, 4.0f };
    ColliderComponent floorCollider{};
    floorCollider.HalfExtents = floorTransform.Scale * 0.5f;
    floorCollider.Restitution = 0.0f;
    floor.AddComponent<ColliderComponent>(floorCollider);
    RigidBodyComponent floorBody{};
    floorBody.SetBodyType(BodyType::Static);
    floor.AddComponent<RigidBodyComponent>(floorBody);
    if (cube != nullptr && floorMaterial != nullptr)
    {
        floor.AddComponent<MeshRendererComponent>(MeshRendererComponent{ cube, floorMaterial });
    }

    const auto setup = CreateSetup();
    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        // 氷の見た目は当たり判定と大きさが変わるため、MeshRendererComponentを付けずDrawBodiesで描きます。
        Entity entity = CreateEntity("Thermal Body");
        entity.AddComponent<RigidBodyComponent>(RigidBodyComponent{});
        ColliderComponent collider{};
        collider.HalfExtents = setup[index].m_HalfExtents;
        collider.Restitution = 0.0f;
        entity.AddComponent<ColliderComponent>(collider);
        entity.AddComponent<ph::ThermalBodyComponent>(ph::ThermalBodyComponent{});
        ph::ThermalRigidContactComponent contact{};
        contact.NominalContactAreaPerPoint = ContactAreaPerPoint;
        contact.ConductionDistance = setup[index].m_ConductionDistance;
        entity.AddComponent<ph::ThermalRigidContactComponent>(contact);
        m_Bodies[index] = entity;
    }

    m_Camera = CreateEntity("Thermal Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = { 0.0f, 3.8f, 8.0f };
    view.Rotation = { CameraPitch, 0.0f, 0.0f };
    ResetBodies();
}

void ThermalContactScene::ResetBodies()
{
    m_StepCount = 0u;
    m_IsLifted = false;
    const auto setup = CreateSetup();
    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        TransformComponent transform{};
        transform.Position = setup[index].m_Position;
        transform.Scale = setup[index].m_HalfExtents * 2.0f;
        m_Bodies[index].GetComponent<TransformComponent>() = transform;
        m_Bodies[index].GetComponent<ph::ThermalBodyComponent>().Body = setup[index].m_Thermal;

        RigidBodyComponent body{};
        body.SetMass(1.0f);
        // 休眠しても接触が残るかどうかに熱の計算を依存させません。
        body.AllowSleep = false;
        m_Bodies[index].GetComponent<RigidBodyComponent>() = body;
        GetPhysicsWorld().Teleport(*this, m_Bodies[index], transform.Position);
    }
}

void ThermalContactScene::SetLifted(bool isLifted)
{
    m_IsLifted = isLifted;
    const auto setup = CreateSetup();
    for (const std::size_t index : { s_HotBox, s_Ice })
    {
        // 持ち上げた位置で重力を切って浮かせます。下ろすときは初期位置へ戻し、落下の衝撃を与えません。
        auto& body = m_Bodies[index].GetComponent<RigidBodyComponent>();
        body.UseGravity = isLifted == false;
        body.LinearVelocity = {};
        body.AngularVelocity = {};
        m_Bodies[index].GetComponent<TransformComponent>().Rotation = {};
        const float height = isLifted == true ? LiftHeight : 0.0f;
        GetPhysicsWorld().Teleport(*this, m_Bodies[index], setup[index].m_Position + math::Vec3{ 0.0f, height, 0.0f });
    }
}

const ph::ThermalBody& ThermalContactScene::GetThermalBody(std::size_t index) const
{
    return m_Bodies[index].GetComponent<ph::ThermalBodyComponent>().Body;
}

double ThermalContactScene::ComputeTotalHeat() const
{
    double total = 0.0;
    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        const ph::ThermalBody& body = GetThermalBody(index);
        const double mass = body.Mass;
        const double temperature = body.Temperature;
        if (body.LatentHeatOfFusion <= 0.0f || body.MeltFraction <= 0.0f)
        {
            total += mass * body.Material.SpecificHeatCapacity * temperature;
            continue;
        }
        // 融け始めた後は、融点までの固体の顕熱、潜熱、融点を超えた液体の顕熱に分けます。
        const double meltingPoint = body.PhaseChangeTemperature;
        total += mass * (body.Material.SpecificHeatCapacity * meltingPoint
            + static_cast<double>(body.LatentHeatOfFusion) * body.MeltFraction
            + body.LiquidSpecificHeatCapacity * (temperature - meltingPoint));
    }
    return total;
}

class ThermalContactScene::RewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<RewindState>(*this); }
    std::size_t GetAllocatedBytes() const override { return sizeof(RewindState); }

    uint64_t StepCount = 0u;
    bool IsLifted = false;
};

std::unique_ptr<SceneRewindState> ThermalContactScene::CreateRewindState() const
{
    return std::make_unique<RewindState>();
}

void ThermalContactScene::CaptureRewindState(SceneRewindState& state) const
{
    RewindState& destination = static_cast<RewindState&>(state);
    destination.StepCount = m_StepCount;
    destination.IsLifted = m_IsLifted;
}

bool ThermalContactScene::CanRestoreRewindState(const SceneRewindState&) const
{
    return true;
}

void ThermalContactScene::RestoreRewindState(SceneRewindState& state) noexcept
{
    RewindState& source = static_cast<RewindState&>(state);
    m_StepCount = source.StepCount;
    m_IsLifted = source.IsLifted;
}

void ThermalContactScene::OnEvent(Event& event)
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
        ResetBodies();
    }
    if (key.GetKeyCode() == Key::Space)
    {
        m_IsPaused = m_IsPaused == false;
    }
    if (key.GetKeyCode() == Key::L)
    {
        SetLifted(m_IsLifted == false);
    }
}

bool ThermalContactScene::ShouldUpdateSimulation() const
{
    return m_IsPaused == false;
}

void ThermalContactScene::OnAfterPhysicsStep()
{
    ++m_StepCount;
}

void ThermalContactScene::DrawBodies()
{
    // Cube Meshの頂点色は橙色です。指定した色で見えるよう、代表的な面の色で割ります。
    const math::Vec3 cubeColor{ 0.9f, 0.62f, 0.34f };
    for (std::size_t index = 0u; index < s_BodyCount; ++index)
    {
        const ph::ThermalBody& body = GetThermalBody(index);
        TransformComponent transform = m_Bodies[index].GetComponent<TransformComponent>();
        math::Vec3 color = GetTemperatureColor(body.Temperature);
        if (index == s_Ice)
        {
            color = Mix({ 0.85f, 0.95f, 1.0f }, { 0.1f, 0.4f, 0.9f }, body.MeltFraction);
            // 底面の位置を変えずに高さだけを下げ、台から浮いて見えないようにします。
            const float fullHeight = transform.Scale.y;
            transform.Scale.y = fullHeight * (1.0f - (1.0f - MeltedHeightRatio) * body.MeltFraction);
            transform.Position.y -= (fullHeight - transform.Scale.y) * 0.5f;
        }
        m_Materials[index]->SetUniform("u_Tint",
            math::Vec3{ color.x / cubeColor.x, color.y / cubeColor.y, color.z / cubeColor.z });
        Renderer::Draw(m_Cube, m_Materials[index], transform.GetTransform());
    }
}

std::vector<std::string> ThermalContactScene::BuildStatusLines() const
{
    // 最小幅320のウィンドウにも収まるよう、1行を25文字以内にします。
    const auto format = [](const char* pLabel, double value, int precision, const char* pUnit)
    {
        std::ostringstream stream;
        stream << pLabel << std::fixed << std::setprecision(precision) << value << pUnit;
        return stream.str();
    };
    return {
        "THERMAL CONTACT",
        format("TIME: ", static_cast<double>(m_StepCount) * GetFixedPhysicsDeltaTime(), 2, " S"),
        format("HOT BOX: ", GetThermalBody(s_HotBox).Temperature, 2, " K"),
        format("COLD BOX: ", GetThermalBody(s_ColdBox).Temperature, 2, " K"),
        format("PLATE: ", GetThermalBody(s_Plate).Temperature, 2, " K"),
        format("ICE: ", GetThermalBody(s_Ice).Temperature, 2, " K"),
        format("LIQUID FRACTION: ", GetThermalBody(s_Ice).MeltFraction, 3, ""),
        format("TOTAL HEAT: ", ComputeTotalHeat() / 1000.0, 3, " KJ"),
        m_IsLifted == true ? "[L] LOWER  [R] RESET" : "[L] LIFT  [R] RESET",
        m_IsPaused == true ? "[SPACE] RESUME" : "[SPACE] PAUSE"
    };
}

void ThermalContactScene::OnRender()
{
    const auto& window = m_pApplication->GetWindow();
    auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this,
        static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
    if (pCamera == nullptr)
    {
        return;
    }
    Renderer::ClearSceneTarget(0.06f, 0.07f, 0.09f, 1.0f);
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    DrawBodies();
    EndRenderScene(this);
    m_StatusText.Draw(BuildStatusLines());
}
}
