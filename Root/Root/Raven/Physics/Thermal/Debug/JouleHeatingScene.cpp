#include "Raven/Physics/Thermal/Debug/JouleHeatingScene.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <optional>
#include <sstream>

#include "Raven/Core/Application.h"
#include "Raven/Core/Event.h"
#include "Raven/Core/KeyCodes.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Electromagnetism/GridElectromagnetism.h"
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
// 24 cm × 14 cm × 1 cmの板です。1 cmの格子なら、銅の熱伝導が数十秒で見える距離に広がります。
constexpr float CellSize = 0.01f;
constexpr std::uint32_t CellsX = 24u;
constexpr std::uint32_t CellsZ = 14u;
constexpr std::uint32_t NeckBeginX = 9u;
constexpr std::uint32_t NeckEndX = 15u;
constexpr std::uint32_t NeckBeginZ = 5u;
constexpr std::uint32_t NeckEndZ = 9u;

// 銅のおおよその値です。温度による変化は扱いません。
constexpr double ElectricalConductivity = 6.0e7;   // [S/m]
constexpr double VolumetricHeatCapacity = 3.45e6;  // [J/(m³ K)]
constexpr double ThermalConductivity = 400.0;      // [W/(m K)]
constexpr double ElectrodeVoltage = 0.16;          // [V]
constexpr double InitialTemperature = 293.15;      // [K]

constexpr float ColdColorTemperature = 290.0f;
constexpr float HotColorTemperature = 600.0f;
constexpr float CameraPitch = -1.0f;
constexpr float CameraDistance = 0.32f;

ph::DenseSDFGrid CreateGrid()
{
    return { { -0.5f * CellSize * CellsX, 0.0f, -0.5f * CellSize * CellsZ },
        { CellSize, CellSize, CellSize }, { CellsX, 1u, CellsZ } };
}

bool IsConductor(std::uint32_t x, std::uint32_t z)
{
    return x < NeckBeginX || x >= NeckEndX || (z >= NeckBeginZ && z < NeckEndZ);
}

double IntegrateCells(std::span<const double> density)
{
    constexpr double cellVolume = static_cast<double>(CellSize) * CellSize * CellSize;
    return std::accumulate(density.begin(), density.end(), 0.0) * cellVolume;
}
}

JouleHeatingScene::JouleHeatingScene()
    : m_DebugRenderer(*this)
{
}

JouleHeatingScene::~JouleHeatingScene() = default;

JouleHeatingScene::JouleHeatingScene(Application& application)
    : m_pApplication(&application), m_DebugRenderer(*this)
{
}

void JouleHeatingScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "Joule Heating";
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    const Ref<Pipeline> sharedPipeline = Renderer::CreateUnlitScenePipeline(pipeline);
    for (std::size_t index = 0u; index < s_ColorCount; ++index)
    {
        // 青、黄、赤の順に変えます。Cube Meshの頂点色は橙色なので、代表的な面の色で割って打ち消します。
        const float ratio = static_cast<float>(index) / static_cast<float>(s_ColorCount - 1u);
        const math::Vec3 cold{ 0.1f, 0.25f, 0.7f };
        const math::Vec3 middle{ 0.95f, 0.8f, 0.2f };
        const math::Vec3 hot{ 1.0f, 0.15f, 0.05f };
        const math::Vec3 color = ratio < 0.5f
            ? cold + (middle - cold) * (ratio * 2.0f) : middle + (hot - middle) * (ratio * 2.0f - 1.0f);
        m_Palette[index] = CreateRef<Material>(sharedPipeline);
        m_Palette[index]->SetUniform("u_Tint", math::Vec3{ color.x / 0.9f, color.y / 0.62f, color.z / 0.34f });
        m_Palette[index]->SetUniform("u_Alpha", 1.0f);
    }
    m_Cube = PrimitiveMeshFactory::CreateCube();

    if (InitializeSimulation() == false)
    {
        std::cerr << "[JouleHeatingScene] Failed to solve the electric potential.\n";
    }
}

bool JouleHeatingScene::InitializeSimulation()
{
    m_Camera = CreateEntity("Joule Camera");
    CameraComponent camera{};
    camera.Primary = true;
    // 板が24 cmと小さいため、近い面も切り取られないようにします。
    camera.Camera.SetPerspective(0.7854f, 0.01f, 10.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = math::Vec3{ 0.0f, -std::sin(CameraPitch), std::cos(CameraPitch) } * CameraDistance;
    view.Rotation = { CameraPitch, 0.0f, 0.0f };

    // 断面表示は、板の厚さの中央を同じ温度範囲の色で示します。
    auto& settings = m_DebugRenderer.GetSettings();
    settings.TemperatureSliceCoordinate = CellSize * 0.5f;
    settings.TemperatureMinimum = ColdColorTemperature;
    settings.TemperatureMaximum = HotColorTemperature;

    ph::ElectromagneticMaterialGrid material{};
    material.Grid = CreateGrid();
    material.Materials = { ph::ElectromagneticMaterial{}, ph::ElectromagneticMaterial{ ElectricalConductivity } };
    const std::size_t cellCount = material.Grid.GetVoxelCount();
    std::vector<std::optional<double>> electrodes(cellCount);
    material.MaterialIDs.resize(cellCount);
    for (std::uint32_t z = 0u; z < CellsZ; ++z)
    {
        for (std::uint32_t x = 0u; x < CellsX; ++x)
        {
            const std::size_t cell = x + static_cast<std::size_t>(CellsX) * z;
            material.MaterialIDs[cell] = IsConductor(x, z) == true ? 1u : 0u;
        }
        electrodes[static_cast<std::size_t>(CellsX) * z] = ElectrodeVoltage;
        electrodes[static_cast<std::size_t>(CellsX) * z + CellsX - 1u] = 0.0;
    }
    constexpr std::uint32_t maximumIterations = 2000u;
    constexpr double relativeTolerance = 1.0e-10;
    if (ph::SolveElectromagneticPotential(material, ph::ElectromagneticPotentialMode::SteadyCurrent, electrodes, {},
            maximumIterations, relativeTolerance, m_Electrical) != ph::ElectromagneticSolveStatus::Converged)
    {
        return false;
    }
    m_Power = IntegrateCells(m_Electrical->JouleHeat);
    ResetTemperature();
    return m_Thermal != nullptr;
}

void JouleHeatingScene::ResetTemperature()
{
    if (m_Electrical == nullptr)
    {
        return;
    }
    const ph::DenseSDFGrid grid = CreateGrid();
    const std::vector<double> temperatures(grid.GetVoxelCount(), InitialTemperature);
    auto field = ph::GridTemperatureField::Create(grid, VolumetricHeatCapacity, ThermalConductivity, temperatures);
    if (field.has_value() == false)
    {
        return;
    }
    // GridTemperatureFieldには温度を書き戻すAPIがないため、場ごと作り直して登録を差し替えます。
    m_Thermal = std::make_shared<ph::GridThermalCoupling>(std::move(*field));
    GetPhysicsSimulationWorld().SetGridThermalCoupling(m_Thermal);
    m_InitialEnergy = m_Thermal->GetField().GetTotalEnergy();
    m_SuppliedHeat = 0.0;
    m_StepCount = 0u;
    SetCurrentEnabled(true);
}

void JouleHeatingScene::SetCurrentEnabled(bool isEnabled)
{
    if (m_Thermal == nullptr)
    {
        return;
    }
    if (m_Thermal->SetJouleHeating(isEnabled == true ? m_Electrical : nullptr) == true)
    {
        m_IsCurrentEnabled = isEnabled;
    }
}

double JouleHeatingScene::GetStoredHeat() const
{
    return m_Thermal != nullptr ? m_Thermal->GetField().GetTotalEnergy() - m_InitialEnergy : 0.0;
}

// 温度と熱源はGridThermalCouplingの写しに含まれるため、画面に表示する集計だけを保存します。
class JouleHeatingScene::RewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<RewindState>(*this); }
    std::size_t GetAllocatedBytes() const override { return sizeof(RewindState); }

    double SuppliedHeat = 0.0;
    uint64_t StepCount = 0u;
    bool IsCurrentEnabled = true;
};

std::unique_ptr<SceneRewindState> JouleHeatingScene::CreateRewindState() const
{
    return std::make_unique<RewindState>();
}

void JouleHeatingScene::CaptureRewindState(SceneRewindState& state) const
{
    RewindState& destination = static_cast<RewindState&>(state);
    destination.SuppliedHeat = m_SuppliedHeat;
    destination.StepCount = m_StepCount;
    destination.IsCurrentEnabled = m_IsCurrentEnabled;
}

bool JouleHeatingScene::CanRestoreRewindState(const SceneRewindState&) const
{
    return true;
}

void JouleHeatingScene::RestoreRewindState(SceneRewindState& state) noexcept
{
    RewindState& source = static_cast<RewindState&>(state);
    m_SuppliedHeat = source.SuppliedHeat;
    m_StepCount = source.StepCount;
    m_IsCurrentEnabled = source.IsCurrentEnabled;
}

void JouleHeatingScene::OnEvent(Event& event)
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
    if (key.GetKeyCode() == Key::E)
    {
        SetCurrentEnabled(m_IsCurrentEnabled == false);
    }
    if (key.GetKeyCode() == Key::G)
    {
        bool& isVisible = m_DebugRenderer.GetSettings().ShowGridTemperatureField;
        isVisible = isVisible == false;
    }
    if (key.GetKeyCode() == Key::R)
    {
        ResetTemperature();
    }
    if (key.GetKeyCode() == Key::Space)
    {
        m_IsPaused = m_IsPaused == false;
    }
}

bool JouleHeatingScene::ShouldUpdateSimulation() const
{
    return m_IsPaused == false;
}

void JouleHeatingScene::OnAfterPhysicsStep()
{
    ++m_StepCount;
    // 温度を更新できなかったステップの熱を、供給した量に含めません。
    if (m_IsCurrentEnabled == true && m_Thermal != nullptr
        && m_Thermal->GetLastStatus() == ph::GridThermalStepStatus::Advanced)
    {
        m_SuppliedHeat += m_Power * static_cast<double>(GetFixedPhysicsDeltaTime());
    }
}

void JouleHeatingScene::DrawCells()
{
    if (m_Thermal == nullptr)
    {
        return;
    }
    const auto& field = m_Thermal->GetField();
    const auto temperatures = field.GetTemperatures();
    TransformComponent transform{};
    for (std::uint32_t z = 0u; z < CellsZ; ++z)
    {
        for (std::uint32_t x = 0u; x < CellsX; ++x)
        {
            const float temperature = static_cast<float>(temperatures[x + static_cast<std::size_t>(CellsX) * z]);
            const float ratio = std::clamp((temperature - ColdColorTemperature)
                / (HotColorTemperature - ColdColorTemperature), 0.0f, 1.0f);
            const auto color = static_cast<std::size_t>(ratio * static_cast<float>(s_ColorCount - 1u) + 0.5f);
            // 絶縁体は低くして、導体の形がわかるようにします。
            const float height = IsConductor(x, z) == true ? CellSize : CellSize * 0.2f;
            transform.Position = field.GetGrid().GetCellCenter(x, 0u, z);
            transform.Position.y = height * 0.5f;
            transform.Scale = { CellSize * 0.94f, height, CellSize * 0.94f };
            Renderer::Draw(m_Cube, m_Palette[color], transform.GetTransform());
        }
    }
}

std::vector<std::string> JouleHeatingScene::BuildStatusLines() const
{
    if (m_Thermal == nullptr)
    {
        return { "JOULE HEATING", "[SOLVE FAILED]" };
    }
    // 最小幅320のウィンドウにも収まるよう、1行を25文字以内にします。
    const auto format = [](const char* pLabel, double value, int precision, const char* pUnit)
    {
        std::ostringstream stream;
        stream << pLabel << std::fixed << std::setprecision(precision) << value << pUnit;
        return stream.str();
    };
    const auto temperatures = m_Thermal->GetField().GetTemperatures();
    const auto [minimum, maximum] = std::minmax_element(temperatures.begin(), temperatures.end());
    return {
        "JOULE HEATING",
        format("TIME: ", static_cast<double>(m_StepCount) * GetFixedPhysicsDeltaTime(), 2, " S"),
        format("POWER: ", m_IsCurrentEnabled == true ? m_Power : 0.0, 1, " W"),
        format("MAX: ", *maximum, 2, " K"),
        format("MIN: ", *minimum, 2, " K"),
        format("SUPPLIED: ", m_SuppliedHeat / 1000.0, 3, " KJ"),
        format("STORED: ", GetStoredHeat() / 1000.0, 3, " KJ"),
        m_IsCurrentEnabled == true ? "[E] CURRENT OFF" : "[E] CURRENT ON",
        "[G] SLICE  [R] RESET",
        m_IsPaused == true ? "[SPACE] RESUME" : "[SPACE] PAUSE"
    };
}

void JouleHeatingScene::OnRender()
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
    DrawCells();
    EndRenderScene(this);
    m_StatusText.Draw(BuildStatusLines());
}
}
