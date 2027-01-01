#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#include <fstream>
#include <iterator>

namespace Raven::ph
{
namespace
{
// Ravenのアプリは、Raven/Assetsのあるフォルダから実行する。
constexpr const char* s_pShaderDirectory = "Raven/Assets/Shaders/";
}

std::string ReadFluidShader(const char* pName)
{
    std::ifstream file(std::string(s_pShaderDirectory) + pName, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool PrepareGridFluidShaders(RHIComputePipelineSpecification& sdf, RHIComputePipelineSpecification& grid,
    RHIComputePipelineSpecification& particles)
{
    const auto distance = LoadGPUPhysicsShader(s_pShaderDirectory, GPUPhysicsShader::DenseSDF);
    const auto velocity = LoadGPUPhysicsShader(s_pShaderDirectory, GPUPhysicsShader::GridFluidVelocity);
    const auto particle = LoadGPUPhysicsShader(s_pShaderDirectory, GPUPhysicsShader::GridFluidParticles);
    if (distance.has_value() == false || velocity.has_value() == false || particle.has_value() == false)
    {
        return false;
    }
    sdf.OpenGLSource = distance->OpenGLSource;
    grid.OpenGLSource = velocity->OpenGLSource;
    particles.OpenGLSource = particle->OpenGLSource;
    return true;
}

SceneFluidSimulation::~SceneFluidSimulation() = default;

std::optional<SceneFluidSettings> LoadSceneFluidSettings(const std::filesystem::path& path)
{
    std::ifstream input(path);
    int version = 0;
    int solver = 0;
    int mode = 0;
    bool requiresCoupling = true;
    bool isPlaying = true;
    if ((input >> version >> solver >> mode >> requiresCoupling >> isPlaying) &&
        version == 1 && solver >= 0 && solver <= 1 && mode >= 0 && mode <= 2)
    {
        return SceneFluidSettings{static_cast<SceneFluidSolver>(solver), static_cast<PhysicsExecutionMode>(mode),
            requiresCoupling, isPlaying};
    }
    return std::nullopt;
}

bool SaveSceneFluidSettings(const std::filesystem::path& path, const SceneFluidSettings& settings)
{
    std::ofstream output(path, std::ios::trunc);
    output << "1 " << static_cast<int>(settings.m_Solver) << ' ' << static_cast<int>(settings.m_Mode)
        << ' ' << settings.m_RequiresCoupling << ' ' << settings.m_IsPlaying << '\n';
    output.close();
    return static_cast<bool>(output);
}

bool SceneFluidSimulation::Configure(const SceneFluidSettings& settings, const SPHSettings& sphSettings,
    std::span<const FluidParticle> particles, float dt, const SPHExecution::GpuDevice* pDevice,
    const DenseSDFGrid& grid, const math::Vec3& obstacleCenter, float obstacleRadius)
{
    std::vector<FluidParticle> initial(particles.begin(), particles.end());
    Reset();
    m_Settings = settings;
    m_Particles = std::move(initial);
    m_Binding.Particles = &m_Particles;
    m_Cpu.SetSettings(sphSettings);
    if (settings.m_Solver == SceneFluidSolver::SPH)
    {
        if (settings.m_Mode == PhysicsExecutionMode::CPU)
        {
            m_Backend = Backend::CPU;
            return true;
        }
        auto execution = CreateScope<SPHExecution>();
        if (execution->Initialize(m_Particles, sphSettings, dt, settings.m_Mode, pDevice,
            {SPHExecution::Timing::Fixed, settings.m_RequiresCoupling}) == false)
        {
            m_Reason = execution->GetLastError();
            return false;
        }
        m_Backend = execution->GetBackend();
        m_Reason = execution->GetSelectionReason();
        if (m_Backend == Backend::GPU)
        {
            m_Sph = std::move(execution);
        }
        return true;
    }
    if (settings.m_Mode == PhysicsExecutionMode::CPU || settings.m_RequiresCoupling)
    {
        m_Reason = Reason::UnsupportedFeature;
        return false;
    }
    if (pDevice == nullptr || pDevice->m_Encoder == nullptr || pDevice->m_Capabilities.Supported == false)
    {
        m_Reason = Reason::Unsupported;
        return false;
    }
    RHIComputePipelineSpecification sdfShader, gridShader, particleShader;
    const auto source = DenseSDFSource::CreateSphere(obstacleCenter, obstacleRadius);
    auto boundary = CreateScope<DenseSDFGenerator>();
    auto solver = CreateScope<GPUGridFluid>();
    GPUGridFluidSettings gridSettings;
    gridSettings.FixedStep = dt;
    gridSettings.ParticleRadius = sphSettings.BoundaryParticleRadius;
    gridSettings.Acceleration = sphSettings.Gravity;
    std::vector<math::Vec3> positions;
    positions.reserve(m_Particles.size());
    for (const auto& particle : m_Particles)
    {
        positions.push_back(particle.Position);
    }
    if (source.has_value() == false || PrepareGridFluidShaders(sdfShader, gridShader, particleShader) == false ||
        boundary->Prepare(*pDevice->m_Encoder, sdfShader, *source, grid) == false ||
        boundary->RecordTexture(*pDevice->m_Encoder) == false ||
        solver->Prepare(pDevice->m_Encoder, gridShader, particleShader, *boundary, gridSettings, positions) == false)
    {
        m_Reason = Reason::PrepareFailed;
        return false;
    }
    m_Boundary = std::move(boundary);
    m_Grid = std::move(solver);
    m_Backend = Backend::GPU;
    return true;
}

void SceneFluidSimulation::Reset()
{
    m_Sph.reset();
    m_Grid.reset();
    m_Boundary.reset();
    m_Particles.clear();
    m_Backend = Backend::None;
    m_Reason = Reason::None;
    m_LastStepMilliseconds = 0.0;
    m_StepGeneration = 0u;
}

void SceneFluidSimulation::SetPlaying(bool isPlaying) { m_Settings.m_IsPlaying = isPlaying; }
void SceneFluidSimulation::SetJobSystem(JobSystem* pJobSystem) { m_pJobSystem = pJobSystem; }
void SceneFluidSimulation::SetOutputCallback(std::function<void()> callback) { m_OutputCallback = std::move(callback); }

namespace
{
class FluidRewindState final : public SceneRewindState
{
public:
    std::unique_ptr<SceneRewindState> Clone() const override { return std::make_unique<FluidRewindState>(*this); }
    std::size_t GetAllocatedBytes() const override
    {
        return sizeof(FluidRewindState) + Particles.capacity() * sizeof(FluidParticle);
    }

    SceneFluidSimulation::Backend Backend = SceneFluidSimulation::Backend::None;
    uint64_t StepGeneration = 0u;
    // SPHSolverは近傍などをStepごとに作り直すため、粒子だけで以後の計算が一致します。
    std::vector<FluidParticle> Particles;
};
}

SceneRewindParticipant* SceneFluidSimulation::GetRewindParticipant()
{
    return m_Backend == Backend::CPU ? this : nullptr;
}

std::unique_ptr<SceneRewindState> SceneFluidSimulation::CreateRewindState() const
{
    return std::make_unique<FluidRewindState>();
}

void SceneFluidSimulation::CaptureRewindState(SceneRewindState& state) const
{
    FluidRewindState& destination = static_cast<FluidRewindState&>(state);
    destination.Backend = m_Backend;
    destination.StepGeneration = m_StepGeneration;
    destination.Particles = m_Particles;
}

bool SceneFluidSimulation::CanRestoreRewindState(const SceneRewindState& state) const
{
    const FluidRewindState& source = static_cast<const FluidRewindState&>(state);
    if (source.Backend != m_Backend || source.Particles.size() != m_Particles.size())
    {
        return false;
    }
    // 停止中のGPU流体はWorldに登録されないため保存されます。計算が進んでいなければ、戻す値はありません。
    return m_Backend != Backend::GPU || source.StepGeneration == m_StepGeneration;
}

void SceneFluidSimulation::RestoreRewindState(SceneRewindState& state) noexcept
{
    FluidRewindState& source = static_cast<FluidRewindState&>(state);
    m_StepGeneration = source.StepGeneration;
    m_Particles.swap(source.Particles);
}

void SceneFluidSimulation::SynchronizeFluidOutput()
{
    if (m_OutputCallback)
    {
        m_OutputCallback();
    }
}

void SceneFluidSimulation::SimulateFluid(float dt)
{
    if (m_Settings.m_IsPlaying == false || m_Backend == Backend::None || dt <= 0.0f)
    {
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    if (m_Sph != nullptr)
    {
        // 描画ではGPU状態を直接参照し、Autoの復旧点だけ8ステップごとに取得します。
        constexpr uint32_t checkpointInterval = 8u;
        if (m_Sph->AdvanceResident(1u) &&
            (m_Sph->GetPendingSteps() < checkpointInterval || m_Sph->Checkpoint()))
        {
            if (m_Sph->GetBackend() == Backend::CPU)
            {
                const auto confirmed = m_Sph->GetConfirmedParticles();
                m_Particles.assign(confirmed.begin(), confirmed.end());
            }
        }
        m_Backend = m_Sph->GetBackend();
        m_Reason = m_Sph->GetSelectionReason();
        if (m_Backend != Backend::GPU)
        {
            m_Sph.reset();
        }
    }
    else if (m_Grid != nullptr)
    {
        m_Grid->SimulateFluid(dt);
        if (m_Grid->IsReady() == false)
        {
            m_Backend = Backend::None;
            m_Reason = Reason::DispatchFailed;
        }
    }
    else
    {
        m_Cpu.Step(m_Particles, dt, m_pJobSystem);
    }
    if (m_Backend != Backend::None)
    {
        ++m_StepGeneration;
    }
    m_LastStepMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

FluidCouplingBinding* SceneFluidSimulation::GetFluidCouplingBinding()
{
    return m_Backend == Backend::CPU && m_Settings.m_RequiresCoupling ? &m_Binding : nullptr;
}
Ref<RHIComputeResource> SceneFluidSimulation::GetParticleBuffer() const
{
    if (m_Backend != Backend::GPU)
    {
        return {};
    }
    return m_Sph != nullptr ? m_Sph->GetParticleBuffer() : m_Grid->GetParticleBuffer();
}
SceneFluidSimulation::Backend SceneFluidSimulation::GetBackend() const { return m_Backend; }
SceneFluidSimulation::Reason SceneFluidSimulation::GetReason() const { return m_Reason; }
std::size_t SceneFluidSimulation::GetParticleCount() const { return m_Particles.size(); }
double SceneFluidSimulation::GetLastStepMilliseconds() const { return m_LastStepMilliseconds; }
uint64_t SceneFluidSimulation::GetStepGeneration() const { return m_StepGeneration; }
const SceneFluidSettings& SceneFluidSimulation::GetSettings() const { return m_Settings; }
std::vector<FluidParticle>& SceneFluidSimulation::GetCpuParticles() { return m_Particles; }
FluidCouplingBinding& SceneFluidSimulation::GetCpuBinding() { return m_Binding; }
}
