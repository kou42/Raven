#include "Raven/Physics/Electromagnetism/Debug/YeeWaveScene.h"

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
#include "Raven/Renderer/Mesh/MeshGeometry.h"
#include "Raven/Renderer/Pipeline/Pipeline.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/SceneCameraSystem.h"

namespace Raven
{
namespace
{
constexpr double CellSize = 0.1;
// 誘電率と透磁率を等しくし、波の速さを1.5にします。1辺4.8を約3秒で横切ります。
constexpr double WaveSpeed = 1.5;
constexpr double PulseX = -1.0;
constexpr double PulseZ = -0.6;
constexpr double PulseWidth = 0.3;

// 吸収層の厚さと強さです。強すぎると層の入口で反射し、弱すぎると外周で反射します。
constexpr std::uint32_t AbsorbingCells = 10u;
constexpr double MaximumDamping = 12.0;

constexpr float HeightScale = 1.5f;
constexpr float CameraPitch = -0.75f;
constexpr float CameraDistance = 7.5f;

const char* GetBoundaryName(ph::YeeBoundary boundary)
{
    switch (boundary)
    {
    case ph::YeeBoundary::Periodic:
        return "BOUNDARY: PERIODIC";
    case ph::YeeBoundary::PerfectConductor:
        return "BOUNDARY: CONDUCTOR";
    case ph::YeeBoundary::Absorbing:
        return "BOUNDARY: ABSORBING";
    }
    return "BOUNDARY: -";
}

ph::YeeBoundary GetNextBoundary(ph::YeeBoundary boundary)
{
    switch (boundary)
    {
    case ph::YeeBoundary::Periodic:
        return ph::YeeBoundary::PerfectConductor;
    case ph::YeeBoundary::PerfectConductor:
        return ph::YeeBoundary::Absorbing;
    case ph::YeeBoundary::Absorbing:
        return ph::YeeBoundary::Periodic;
    }
    return ph::YeeBoundary::Periodic;
}
}

YeeWaveScene::YeeWaveScene() = default;
YeeWaveScene::~YeeWaveScene() = default;

YeeWaveScene::YeeWaveScene(Application& application)
    : m_pApplication(&application)
{
}

void YeeWaveScene::OnCreate()
{
    Scene::OnCreate();

    PipelineSpecification pipeline{};
    pipeline.DebugName = "Yee Wave";
    pipeline.Topology = PrimitiveTopology::Triangles;
    pipeline.Cull = CullMode::None;
    pipeline.FrontFaceMode = FrontFace::CounterClockwise;
    pipeline.DepthTest = true;
    pipeline.DepthWrite = true;
    pipeline.DepthCompare = DepthCompareOperator::Less;
    pipeline.Blend = true;
    auto material = CreateRef<Material>(Renderer::CreateUnlitScenePipeline(pipeline));
    material->SetUniform("u_Tint", math::Vec3{ 1.0f, 1.0f, 1.0f });
    material->SetUniform("u_Alpha", 1.0f);

    m_Geometry = CreateGeometry();
    m_Mesh = CreateRef<Mesh>(m_Geometry);
    Entity surface = CreateEntity("Electric Field Surface");
    surface.AddComponent<MeshRendererComponent>(MeshRendererComponent{ m_Mesh, material });

    CreateCamera();
    ResetField(ph::YeeBoundary::Periodic);
}

Ref<MeshGeometry> YeeWaveScene::CreateGeometry() const
{
    constexpr std::uint32_t side = s_CellCount + 1u;
    std::vector<std::uint32_t> indices;
    indices.reserve(static_cast<std::size_t>(s_CellCount) * s_CellCount * 6u);
    for (std::uint32_t z = 0u; z < s_CellCount; ++z)
    {
        for (std::uint32_t x = 0u; x < s_CellCount; ++x)
        {
            const std::uint32_t corner = z * side + x;
            for (const std::uint32_t offset : { 0u, side, side + 1u, side + 1u, 1u, 0u })
            {
                indices.push_back(corner + offset);
            }
        }
    }
    return CreateRef<MeshGeometry>(std::vector<MeshVertex>(static_cast<std::size_t>(side) * side),
        std::move(indices), GeometryUsage::Dynamic);
}

void YeeWaveScene::CreateCamera()
{
    m_Camera = CreateEntity("Wave Camera");
    CameraComponent camera{};
    camera.Primary = true;
    camera.Camera.SetPerspective(0.7854f, 0.1f, 100.0f);
    m_Camera.AddComponent<CameraComponent>(camera);
    auto& view = m_Camera.GetComponent<TransformComponent>();
    view.Position = math::Vec3{ 0.0f, -std::sin(CameraPitch), std::cos(CameraPitch) } * CameraDistance;
    view.Rotation = { CameraPitch, 0.0f, 0.0f };
}

void YeeWaveScene::ResetField(ph::YeeBoundary boundary)
{
    m_Boundary = boundary;
    m_StepCount = 0u;
    m_Diagnostics.reset();
    m_IsGeometryDirty = true;

    constexpr double origin = -0.5 * CellSize * s_CellCount;
    const auto geometry = ph::numerical::GridGeometry::Create({ origin, 0.0, origin },
        { CellSize, CellSize, CellSize }, { s_CellCount, 1u, s_CellCount });
    if (geometry.has_value() == false)
    {
        m_Field.reset();
        return;
    }

    ph::YeeField electric;
    ph::YeeField magnetic;
    for (std::size_t axis = 0u; axis < electric.size(); ++axis)
    {
        const auto gridAxis = static_cast<ph::numerical::GridAxis>(axis);
        const auto edges = ph::numerical::GridLayout::Create(
            *geometry, ph::numerical::GridPlacement::EdgeCentered, gridAxis);
        const auto faces = ph::numerical::GridLayout::Create(
            *geometry, ph::numerical::GridPlacement::FaceCentered, gridAxis);
        electric[axis].assign(edges->GetSampleCount(), 0.0);
        // 磁場は半ステップ前の値を渡す契約ですが、静止した山から始めるためゼロとします。
        magnetic[axis].assign(faces->GetSampleCount(), 0.0);
    }
    // 断面に垂直なY成分だけに山を置きます。Y方向に一様なので、電場の発散はゼロです。
    constexpr std::uint32_t side = s_CellCount + 1u;
    for (std::uint32_t z = 0u; z < side; ++z)
    {
        for (std::uint32_t x = 0u; x < side; ++x)
        {
            const double offsetX = (origin + CellSize * x - PulseX) / PulseWidth;
            const double offsetZ = (origin + CellSize * z - PulseZ) / PulseWidth;
            electric[1][static_cast<std::size_t>(z) * side + x] =
                std::exp(-0.5 * (offsetX * offsetX + offsetZ * offsetZ));
        }
    }

    ph::YeeBoundarySettings settings{};
    settings.m_Axes = { boundary, ph::YeeBoundary::Periodic, boundary };
    if (boundary == ph::YeeBoundary::Absorbing)
    {
        settings.m_AbsorbingCells = AbsorbingCells;
        settings.m_MaxDampingPerSecond = MaximumDamping;
    }
    const ph::YeeMedium medium{ 1.0 / WaveSpeed, 1.0 / WaveSpeed };
    m_Field = ph::YeeFDTD::Create(*geometry, medium, settings, std::move(electric), std::move(magnetic));
}

double YeeWaveScene::GetFieldTimeStep() const
{
    return static_cast<double>(GetFixedPhysicsDeltaTime()) * static_cast<double>(s_StepInterval);
}

double YeeWaveScene::GetMaximumElectric() const
{
    if (m_Field.has_value() == false)
    {
        return 0.0;
    }
    double maximum = 0.0;
    for (const double value : m_Field->GetElectric()[1])
    {
        maximum = std::max(maximum, std::abs(value));
    }
    return maximum;
}

class YeeWaveScene::RewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<RewindState>(*this); }
    std::size_t GetAllocatedBytes() const override
    {
        std::size_t valueCount = 0u;
        if (Field.has_value() == true)
        {
            for (std::size_t axis = 0u; axis < Field->GetElectric().size(); ++axis)
            {
                valueCount += Field->GetElectric()[axis].capacity() + Field->GetMagnetic()[axis].capacity();
            }
        }
        return sizeof(RewindState) + valueCount * sizeof(double);
    }

    std::optional<ph::YeeFDTD> Field;
    ph::YeeBoundary Boundary = ph::YeeBoundary::Periodic;
    std::optional<ph::YeePeriodicDiagnostics> Diagnostics;
    std::uint64_t StepCount = 0u;
};

std::unique_ptr<SceneRewindState> YeeWaveScene::CreateRewindState() const
{
    return std::make_unique<RewindState>();
}

void YeeWaveScene::CaptureRewindState(SceneRewindState& state) const
{
    RewindState& destination = static_cast<RewindState&>(state);
    destination.Field = m_Field;
    destination.Boundary = m_Boundary;
    destination.Diagnostics = m_Diagnostics;
    destination.StepCount = m_StepCount;
}

bool YeeWaveScene::CanRestoreRewindState(const SceneRewindState&) const
{
    return true;
}

void YeeWaveScene::RestoreRewindState(SceneRewindState& state) noexcept
{
    RewindState& source = static_cast<RewindState&>(state);
    static_assert(std::is_nothrow_swappable_v<std::optional<ph::YeeFDTD>>);
    m_Field.swap(source.Field);
    m_Boundary = source.Boundary;
    m_Diagnostics = source.Diagnostics;
    m_StepCount = source.StepCount;
    m_IsGeometryDirty = true;
}

void YeeWaveScene::OnEvent(Event& event)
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
        ResetField(GetNextBoundary(m_Boundary));
    }
    if (key.GetKeyCode() == Key::R)
    {
        ResetField(m_Boundary);
    }
    if (key.GetKeyCode() == Key::Space)
    {
        m_IsPaused = m_IsPaused == false;
    }
}

bool YeeWaveScene::ShouldUpdateSimulation() const
{
    return m_IsPaused == false;
}

void YeeWaveScene::OnAfterPhysicsStep()
{
    ++m_StepCount;
    if (m_Field.has_value() == false || m_StepCount % s_StepInterval != 0u)
    {
        return;
    }
    if (m_Field->Step(GetFieldTimeStep()) == true)
    {
        m_Diagnostics = m_Field->GetPeriodicDiagnostics();
        m_IsGeometryDirty = true;
    }
}

void YeeWaveScene::UpdateGeometry()
{
    if (m_IsGeometryDirty == false || m_Field.has_value() == false || m_Geometry == nullptr)
    {
        return;
    }
    constexpr std::uint32_t side = s_CellCount + 1u;
    constexpr float cellSize = static_cast<float>(CellSize);
    constexpr float origin = -0.5f * cellSize * static_cast<float>(s_CellCount);
    const auto& electric = m_Field->GetElectric()[1];
    std::vector<MeshVertex> vertices(static_cast<std::size_t>(side) * side);
    for (std::uint32_t z = 0u; z < side; ++z)
    {
        for (std::uint32_t x = 0u; x < side; ++x)
        {
            const std::size_t index = static_cast<std::size_t>(z) * side + x;
            const float value = static_cast<float>(electric[index]);
            MeshVertex& vertex = vertices[index];
            vertex.Position = { origin + cellSize * static_cast<float>(x), value * HeightScale,
                origin + cellSize * static_cast<float>(z) };
            // 広がった後の弱い波も見えるよう、初期値の25%で色を振り切ります。
            const float strength = std::clamp(std::abs(value) * 4.0f, 0.0f, 1.0f);
            const math::Vec3 neutral{ 0.16f, 0.18f, 0.22f };
            const math::Vec3 color = value >= 0.0f
                ? math::Vec3{ 1.0f, 0.3f, 0.15f } : math::Vec3{ 0.2f, 0.55f, 1.0f };
            vertex.Color = neutral + (color - neutral) * strength;
            vertex.Normal = { 0.0f, 1.0f, 0.0f };
        }
    }
    if (m_Geometry->SetVertices(std::move(vertices)) == true)
    {
        m_IsGeometryDirty = false;
    }
}

std::vector<std::string> YeeWaveScene::BuildStatusLines() const
{
    // 最小幅320のウィンドウにも収まるよう、1行を25文字以内にします。
    const auto format = [](const char* pLabel, double value, int precision)
    {
        std::ostringstream stream;
        stream << pLabel << std::fixed << std::setprecision(precision) << value;
        return stream.str();
    };
    return {
        "ELECTROMAGNETIC WAVE",
        GetBoundaryName(m_Boundary),
        format("TIME: ", m_Field.has_value() == true ? m_Field->GetTime() : 0.0, 2),
        format("MAX FIELD: ", GetMaximumElectric(), 4),
        // 周期境界以外では、計算側がエネルギーを提供しません。最初の計算前も値がありません。
        m_Diagnostics.has_value() == true ? format("ENERGY: ", m_Diagnostics->m_Energy, 9) : "ENERGY: -",
        "[TAB] BOUNDARY  [R] RESET",
        m_IsPaused == true ? "[SPACE] RESUME" : "[SPACE] PAUSE"
    };
}

void YeeWaveScene::OnRender()
{
    const auto& window = m_pApplication->GetWindow();
    auto* pCamera = SceneCameraSystem::UpdatePrimaryCamera(*this,
        static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight()));
    if (pCamera == nullptr)
    {
        return;
    }
    UpdateGeometry();
    Renderer::ClearSceneTarget(0.05f, 0.06f, 0.08f, 1.0f);
    Renderer::BeginScene(*pCamera);
    RenderEntities();
    EndRenderScene(this);
    m_StatusText.Draw(BuildStatusLines());
}
}
