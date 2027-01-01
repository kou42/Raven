// PHS08: GPUもGraphics SDKも使わず、Raven::PhysicsGPUが失敗したときの結果とCPUへの切り替えを検証する。
// ここでのEncoderは計算をしない。Shaderの計算結果はPHS08OpenGLTests.cppとGPU統合テストで確認する。
#include "Raven/Physics/Field/SparseSDF.h"
#include "Raven/Physics/Fluid/GPUGridFluid.h"
#include "Raven/Physics/Fluid/GPUSPHFallback.h"
#include "Raven/Physics/Fluid/SPHExecution.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/Execution/GPUAMRDiffusion1D.h"
#include "Raven/Physics/Numerical/Execution/GPUGridPoisson.h"
#include "Raven/Physics/Numerical/Execution/GPUSparseGridResources.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Standalone/GPUPhysicsShader.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace Physics = Raven::ph;
namespace Numerical = Raven::ph::numerical;
using MathVec3 = Raven::math::Vec3;
using Shader = Physics::GPUPhysicsShader;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;

namespace
{
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

// 生きているResourceとPipelineの数。Encoderと計算クラスを破棄した後に0へ戻ることを確認する。
int g_LiveObjects = 0;

struct LiveCounter
{
    LiveCounter()
    {
        ++g_LiveObjects;
    }
    LiveCounter(const LiveCounter&) = delete;
    LiveCounter& operator=(const LiveCounter&) = delete;
    ~LiveCounter()
    {
        --g_LiveObjects;
    }
};

struct FakePipeline final : Raven::RHIComputePipeline
{
    LiveCounter m_Counter;
    const void* m_pOwner = nullptr;
};

struct FakeResource final : Raven::RHIComputeResource
{
    LiveCounter m_Counter;
    std::vector<std::byte> m_Bytes;
};

struct FakeReadback final : Raven::RHIComputeReadback
{
    std::vector<std::byte> m_Bytes;
    Raven::RHIComputeReadbackStatus m_Status = Raven::RHIComputeReadbackStatus::Ready;
    Raven::RHIComputeReadbackStatus Poll(std::vector<std::byte>& data) override
    {
        if (m_Status == Raven::RHIComputeReadbackStatus::Ready)
        {
            data = m_Bytes;
        }
        return m_Status;
    }
};

// 各操作の残り成功回数。0になった次の呼び出しから失敗する。
struct FailurePlan
{
    int m_Pipelines = std::numeric_limits<int>::max();
    int m_Buffers = std::numeric_limits<int>::max();
    int m_Dispatches = std::numeric_limits<int>::max();
    int m_Readbacks = std::numeric_limits<int>::max();
    Raven::RHIComputeReadbackStatus m_ReadbackStatus = Raven::RHIComputeReadbackStatus::Ready;
};

class FakeEncoder final : public Raven::RHIComputeCommandEncoder
{
public:
    explicit FakeEncoder(const FailurePlan& plan = {}) : m_Plan(plan) {}

    Raven::Ref<Raven::RHIComputePipeline> CreatePipeline(const Raven::RHIComputePipelineSpecification& specification) override
    {
        if (Consume(m_Plan.m_Pipelines) == false || specification.OpenGLSource.empty())
        {
            return nullptr;
        }
        auto pipeline = Raven::CreateRef<FakePipeline>();
        pipeline->m_pOwner = this;
        return pipeline;
    }

    Raven::Ref<Raven::RHIComputeResource> CreateStorageBuffer(std::size_t size, const void* pInitialData) override
    {
        if (Consume(m_Plan.m_Buffers) == false)
        {
            return nullptr;
        }
        auto resource = Raven::CreateRef<FakeResource>();
        resource->m_Bytes.resize(size);
        if (pInitialData != nullptr)
        {
            std::memcpy(resource->m_Bytes.data(), pInitialData, size);
        }
        return resource;
    }

    Raven::Ref<Raven::RHIComputeResource> CreateStorageImage3D(const Raven::RHIComputeExtent&) override
    {
        return Raven::CreateRef<FakeResource>();
    }

    bool Dispatch(const Raven::Ref<Raven::RHIComputePipeline>& pipeline,
        std::span<const Raven::RHIComputeBinding>, const Raven::RHIComputeExtent&) override
    {
        // 別のEncoderで作ったPipelineは、OpenGLのEncoderと同じく受け付けない。
        return pipeline != nullptr && static_cast<const FakePipeline&>(*pipeline).m_pOwner == this &&
            Consume(m_Plan.m_Dispatches);
    }

    bool Barrier(Raven::RHIComputeConsumer) override
    {
        return true;
    }

    Raven::Ref<Raven::RHIComputeReadback> RequestBufferReadback(
        const Raven::Ref<Raven::RHIComputeResource>& resource, std::size_t offset, std::size_t size) override
    {
        if (Consume(m_Plan.m_Readbacks) == false)
        {
            return nullptr;
        }
        const auto& bytes = static_cast<const FakeResource&>(*resource).m_Bytes;
        auto readback = Raven::CreateRef<FakeReadback>();
        readback->m_Status = m_Plan.m_ReadbackStatus;
        readback->m_Bytes.assign(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
            bytes.begin() + static_cast<std::ptrdiff_t>(offset + size));
        return readback;
    }

    bool CanPrepareResources() const override
    {
        return true;
    }

private:
    static bool Consume(int& remaining)
    {
        if (remaining == 0)
        {
            return false;
        }
        --remaining;
        return true;
    }

    FailurePlan m_Plan;
};

Raven::RHIComputeCapabilities MakeCapabilities()
{
    Raven::RHIComputeCapabilities capabilities;
    capabilities.Supported = true;
    capabilities.MaxGroups = {65535, 65535, 65535};
    capabilities.MaxLocalSize = {1024, 1024, 1024};
    capabilities.MaxInvocations = 1024;
    capabilities.MaxStorageBufferSlots = 16;
    capabilities.MaxStorageImageSlots = 8;
    capabilities.MaxStorageTexture3DSize = 2048;
    capabilities.MaxStorageBufferBytes = 1u << 27;
    capabilities.SupportsShaderFloat64 = true;
    return capabilities;
}

Raven::RHIComputePipelineSpecification Load(Shader shader)
{
    const auto specification = Physics::LoadGPUPhysicsShader(RAVEN_PHYSICS_SHADER_DIRECTORY, shader);
    Check(specification.has_value(), "load shader");
    return *specification;
}

// ---- Shaderの読み込み ----

void WriteText(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream file(path, std::ios::binary);
    file << text;
    Check(file.good(), "write test shader");
}

void TestShaderLoading()
{
    for (const auto shader : {Shader::DenseSDF, Shader::SparseSDF, Shader::SPH, Shader::GridFluidVelocity,
        Shader::GridFluidParticles, Shader::GridPoisson, Shader::Reduction, Shader::AMRDiffusion1D})
    {
        const auto source = Load(shader).OpenGLSource;
        Check(source.starts_with("#version") && source.find("#include") == std::string::npos, "self contained source");
    }
    const auto velocity = Load(Shader::GridFluidVelocity).OpenGLSource;
    const auto particles = Load(Shader::GridFluidParticles).OpenGLSource;
    const std::string define = "#define RAVEN_GRID\n";
    const auto position = velocity.find(define);
    Check(position == velocity.find('\n') + 1, "grid define follows the version line");
    Check(velocity.substr(0, position) + velocity.substr(position + define.size()) == particles, "only the define differs");

    // 実行時のカレントフォルダには依存しない。このテストは空の作業フォルダへ移ってから呼ばれる。
    Check(std::filesystem::is_empty(std::filesystem::current_path()), "working directory has no shaders");
    Check(Physics::LoadGPUPhysicsShader("missing-directory", Shader::SPH).has_value() == false, "missing directory");

    const auto directory = std::filesystem::current_path() / "shaders";
    std::filesystem::create_directory(directory);
    WriteText(directory / "DenseSDF.comp", "#version 430\n#include \"DenseSDF.inc\"\n");
    Check(Physics::LoadGPUPhysicsShader(directory, Shader::DenseSDF).has_value() == false, "missing include");
    WriteText(directory / "DenseSDF.inc", "#include \"DenseSDF.inc\"\n");
    Check(Physics::LoadGPUPhysicsShader(directory, Shader::DenseSDF).has_value() == false, "cyclic include");
    WriteText(directory / "DenseSDF.inc", "float value;");
    const auto replaced = Physics::LoadGPUPhysicsShader(directory, Shader::DenseSDF);
    Check(replaced.has_value() && replaced->OpenGLSource == "#version 430\nfloat value;\n", "include expansion");
    WriteText(directory / "GPUSPH.comp", "");
    Check(Physics::LoadGPUPhysicsShader(directory, Shader::SPH).has_value() == false, "empty shader");
    std::filesystem::remove_all(directory);
}

// ---- SPHのCPUへの切り替え ----

constexpr float Step = 0.002f;

std::vector<Physics::FluidParticle> MakeParticles()
{
    std::vector<Physics::FluidParticle> particles;
    for (int z = 0; z < 4; ++z)
    {
        for (int y = 0; y < 4; ++y)
        {
            for (int x = 0; x < 4; ++x)
            {
                Physics::FluidParticle particle;
                particle.Position = {0.06f * x, 0.06f * y, 0.06f * z};
                particle.Mass = 0.2f;
                particles.push_back(particle);
            }
        }
    }
    return particles;
}

bool AreEqual(std::span<const Physics::FluidParticle> left, std::span<const Physics::FluidParticle> right)
{
    if (left.size() != right.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            if (left[index].Position[axis] != right[index].Position[axis] ||
                left[index].Velocity[axis] != right[index].Velocity[axis])
            {
                return false;
            }
        }
    }
    return true;
}

std::vector<Physics::FluidParticle> SolveOnCpu(std::uint32_t steps)
{
    auto particles = MakeParticles();
    Physics::SPHSettings settings;
    settings.StableTimeStepEnabled = false;
    Physics::SPHSolver solver(settings);
    for (std::uint32_t step = 0; step < steps; ++step)
    {
        solver.Step(particles, Step);
    }
    return particles;
}

Execution::GpuDevice MakeDevice(const FailurePlan& plan)
{
    Execution::GpuDevice device;
    device.m_Encoder = Raven::CreateRef<FakeEncoder>(plan);
    device.m_Capabilities = MakeCapabilities();
    device.m_ShaderSource = Load(Shader::SPH).OpenGLSource;
    return device;
}

// 準備の時点で使えない場合。AutoはCPUで始まり、GPUの指定は状態を作らずに失敗する。
void CheckUnavailable(const Execution::GpuDevice* pDevice, Execution::Reason reason, const char* pLabel)
{
    Execution automatic;
    Check(automatic.Initialize(MakeParticles(), {}, Step, Mode::Auto, pDevice), pLabel);
    Check(automatic.GetBackend() == Execution::Backend::CPU && automatic.GetSelectionReason() == reason, pLabel);
    Check(automatic.Advance(3) && AreEqual(automatic.GetConfirmedParticles(), SolveOnCpu(3)), pLabel);

    Execution forced;
    Check(forced.Initialize(MakeParticles(), {}, Step, Mode::GPU, pDevice) == false, pLabel);
    Check(forced.GetBackend() == Execution::Backend::None && forced.GetLastError() == reason, pLabel);
}

void TestSphUnavailable()
{
    CheckUnavailable(nullptr, Execution::Reason::Unsupported, "no device");
    auto device = MakeDevice({});
    device.m_Capabilities.Supported = false;
    CheckUnavailable(&device, Execution::Reason::Unsupported, "unsupported backend");
    device = MakeDevice({});
    device.m_Encoder = nullptr;
    CheckUnavailable(&device, Execution::Reason::Unsupported, "no encoder");
    device = MakeDevice({});
    device.m_Capabilities.MaxStorageBufferBytes = 64;
    CheckUnavailable(&device, Execution::Reason::CapacityExceeded, "capacity");
    device = MakeDevice({.m_Pipelines = 0});
    CheckUnavailable(&device, Execution::Reason::PrepareFailed, "pipeline failure");
    device = MakeDevice({.m_Buffers = 0});
    CheckUnavailable(&device, Execution::Reason::PrepareFailed, "buffer failure");
    device = MakeDevice({});
    device.m_ShaderSource.clear();
    CheckUnavailable(&device, Execution::Reason::PrepareFailed, "missing shader source");
}

// 実行中に失敗した場合。Autoは最後の確定状態から同じ区間をCPUで計算し直す。
void CheckRuntimeFailure(const FailurePlan& plan, Execution::Reason reason, const char* pLabel)
{
    const auto timeout = std::chrono::milliseconds(5);
    const auto device = MakeDevice(plan);
    Execution automatic;
    Check(automatic.Initialize(MakeParticles(), {}, Step, Mode::Auto, &device), pLabel);
    Check(automatic.GetBackend() == Execution::Backend::GPU, pLabel);
    Check(automatic.Advance(4, timeout), pLabel);
    Check(automatic.GetBackend() == Execution::Backend::CPU && automatic.GetSelectionReason() == reason, pLabel);
    Check(automatic.GetCompletedSteps() == 4 && automatic.GetPendingSteps() == 0, pLabel);
    Check(AreEqual(automatic.GetConfirmedParticles(), SolveOnCpu(4)), pLabel);

    // GPUの指定と、CFLで刻みを決めるAdaptiveは、自動では切り替わらない。確定状態は開始時のまま残る。
    const auto forcedDevice = MakeDevice(plan);
    Execution forced;
    Check(forced.Initialize(MakeParticles(), {}, Step, Mode::GPU, &forcedDevice), pLabel);
    Check(forced.Advance(4, timeout) == false && forced.GetLastError() == reason, pLabel);
    Check(forced.GetBackend() == Execution::Backend::None && forced.GetCompletedSteps() == 0, pLabel);
    Check(AreEqual(forced.GetConfirmedParticles(), MakeParticles()), pLabel);
    // 利用側がCPUを選び直せば、確定状態から続けられる。
    Check(forced.SwitchMode(Mode::CPU) && forced.Advance(4), pLabel);
    Check(AreEqual(forced.GetConfirmedParticles(), SolveOnCpu(4)), pLabel);

    const auto fallbackDevice = MakeDevice(plan);
    Physics::GPUSPHFallback fallback;
    Check(fallback.Initialize(fallbackDevice.m_Encoder, fallbackDevice.m_Capabilities, MakeParticles(), {}, Step,
        fallbackDevice.m_ShaderSource), pLabel);
    Check(fallback.Advance(4, timeout) && fallback.GetFallbackReason() == reason, pLabel);
    Check(AreEqual(fallback.GetConfirmedParticles(), SolveOnCpu(4)), pLabel);
}

void TestSphRuntimeFailure()
{
    using Status = Raven::RHIComputeReadbackStatus;
    CheckRuntimeFailure({.m_Dispatches = 0}, Execution::Reason::DispatchFailed, "first dispatch");
    // 途中まで記録した後の失敗でも、部分的な結果を使わない。
    CheckRuntimeFailure({.m_Dispatches = 7}, Execution::Reason::DispatchFailed, "partial dispatch");
    CheckRuntimeFailure({.m_Readbacks = 0}, Execution::Reason::ReadbackFailed, "readback request");
    CheckRuntimeFailure({.m_Readbacks = 1}, Execution::Reason::ReadbackFailed, "second readback request");
    CheckRuntimeFailure({.m_ReadbackStatus = Status::Failed}, Execution::Reason::ReadbackFailed, "readback");
    CheckRuntimeFailure({.m_ReadbackStatus = Status::Pending}, Execution::Reason::ReadbackTimedOut, "readback timeout");
}

void TestSphAdaptiveAndResident()
{
    const auto device = MakeDevice({.m_Dispatches = 0});
    Execution adaptive;
    Check(adaptive.Initialize(MakeParticles(), {}, Step, Mode::Auto, &device, {Execution::Timing::Adaptive, false}), "adaptive");
    Check(adaptive.Advance(1) == false && adaptive.GetBackend() == Execution::Backend::None, "adaptive never falls back");

    const auto working = MakeDevice({});
    Execution resident;
    Check(resident.Initialize(MakeParticles(), {}, Step, Mode::GPU, &working), "resident");
    Check(resident.AdvanceResident(2) && resident.GetPendingSteps() == 2 && resident.GetCompletedSteps() == 0, "pending steps");
    Check(AreEqual(resident.GetConfirmedParticles(), MakeParticles()), "confirmed state before checkpoint");
    Check(resident.Checkpoint() && resident.GetPendingSteps() == 0 && resident.GetCompletedSteps() == 2, "checkpoint");
    Check(working.m_Encoder.use_count() > 1, "execution keeps the encoder");

    // 外部連成はCPUの確定状態だけで行う。GPUは選ばれない。
    Execution coupled;
    Check(coupled.Initialize(MakeParticles(), {}, Step, Mode::Auto, &working, {Execution::Timing::Fixed, true}), "coupled");
    Check(coupled.GetSelectionReason() == Execution::Reason::UnsupportedFeature, "coupled reason");

    // 同じ実行を別のEncoderで準備し直す。失敗した準備は、動いている実行を壊さない。
    const auto broken = MakeDevice({.m_Pipelines = 0});
    Check(resident.Initialize(MakeParticles(), {}, Step, Mode::GPU, &broken) == false, "failed re-init");
    Check(resident.GetBackend() == Execution::Backend::GPU && resident.GetCompletedSteps() == 2, "state kept after failure");
    const auto next = MakeDevice({});
    Check(resident.Initialize(MakeParticles(), {}, Step, Mode::GPU, &next) && resident.GetCompletedSteps() == 0, "re-init");
    Check(working.m_Encoder.use_count() == 1 && resident.Advance(1), "old encoder released");
}

// ---- SDFと格子の流体 ----

const Physics::DenseSDFGrid TestGrid{{-1.6f, -1.6f, -1.6f}, {0.2f, 0.2f, 0.2f}, {16, 16, 16}};

void TestFields()
{
    const auto source = *Physics::DenseSDFSource::CreateSphere({}, 0.9f);
    const auto denseShader = Load(Shader::DenseSDF);
    for (const FailurePlan& plan : {FailurePlan{.m_Pipelines = 0}, FailurePlan{.m_Buffers = 0}, FailurePlan{.m_Buffers = 1}})
    {
        FakeEncoder encoder(plan);
        Physics::DenseSDFGenerator generator;
        Check(generator.Prepare(encoder, denseShader, source, TestGrid) == false, "dense prepare failure");
        Check(generator.Record(encoder) == nullptr && generator.GetTexture() == nullptr, "dense publishes nothing");
    }
    FakeEncoder first;
    FakeEncoder second;
    Physics::DenseSDFGenerator generator;
    Check(generator.Prepare(first, denseShader, source, TestGrid) && generator.Record(first) != nullptr, "dense");
    Check(generator.Record(second) == nullptr && generator.RecordTexture(second) == false, "dense other encoder");
    Check(generator.Prepare(second, denseShader, source, TestGrid) && generator.Record(second) != nullptr, "dense re-init");

    const auto sparseShader = Load(Shader::SparseSDF);
    using Status = Physics::SparseSDFUpdateStatus;
    for (const auto readback : {Raven::RHIComputeReadbackStatus::Failed, Raven::RHIComputeReadbackStatus::Pending})
    {
        FakeEncoder encoder({.m_ReadbackStatus = readback});
        Physics::SparseSDFUpdater updater;
        Check(updater.BeginUpdate(source, TestGrid, 0.25f) && updater.PrepareBatch(encoder, sparseShader, 64), "sparse prepare");
        Check(updater.RecordBatch(second) == false, "sparse other encoder");
        Check(updater.RecordBatch(encoder), "sparse record");
        Check(updater.Poll() == (readback == Raven::RHIComputeReadbackStatus::Failed ? Status::Failed : Status::Pending), "sparse poll");
        Check(updater.GetSnapshot() == nullptr, "sparse keeps the previous snapshot");
    }

    const std::array<MathVec3, 2> positions{{{0.0f, 0.0f, 0.0f}, {0.2f, 0.1f, 0.0f}}};
    const Physics::GPUGridFluidSettings settings;
    for (const FailurePlan& plan : {FailurePlan{.m_Pipelines = 1}, FailurePlan{.m_Buffers = 2}})
    {
        Physics::GPUGridFluid fluid;
        Check(fluid.Prepare(Raven::CreateRef<FakeEncoder>(plan), Load(Shader::GridFluidVelocity),
            Load(Shader::GridFluidParticles), generator, settings, positions) == false, "fluid prepare failure");
        Check(fluid.IsReady() == false && fluid.GetParticleBuffer() == nullptr, "fluid publishes nothing");
    }
    Physics::GPUGridFluid fluid;
    Check(fluid.Prepare(Raven::CreateRef<FakeEncoder>(FailurePlan{.m_Dispatches = 1}), Load(Shader::GridFluidVelocity),
        Load(Shader::GridFluidParticles), generator, settings, positions), "fluid prepare");
    fluid.SimulateFluid(settings.FixedStep);
    // 格子の流体には同じ計算をするCPU実装がない。失敗後は止まり、利用側が準備し直す。
    Check(fluid.IsReady() == false, "fluid stops after a dispatch failure");
}

// ---- 数値計算 ----

void TestNumerical()
{
    const auto capabilities = MakeCapabilities();
    const auto geometry = *Numerical::GridGeometry::Create({}, {0.25, 0.25, 0.25}, {4, 4, 4});
    std::array<std::vector<double>, 3> coefficients;
    std::array<std::optional<Numerical::ScalarGridView>, 3> views;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        const auto layout = *Numerical::GridLayout::Create(geometry, Numerical::GridPlacement::FaceCentered,
            static_cast<Numerical::GridAxis>(axis));
        coefficients[axis].assign(layout.GetSampleCount(), 1.0);
        views[axis] = Numerical::ScalarGridView::Create(coefficients[axis], layout);
    }
    Numerical::GridBoundary boundary{};
    boundary[0] = {{Numerical::GridBoundaryType::Dirichlet, 2.0}, {Numerical::GridBoundaryType::Dirichlet, 3.0}};
    const auto poisson = *Numerical::PoissonOperator::Create(geometry, {*views[0], *views[1], *views[2]}, boundary);
    const auto rhs = *poisson.PrepareRhs(std::vector<double>(poisson.GetSize(), 0.0));

    const auto prepare = [&](const Raven::Ref<FakeEncoder>& encoder, const Raven::RHIComputeCapabilities& limits)
    {
        auto plan = std::make_unique<Numerical::GPUGridPoisson>(
            Raven::CreateRef<Raven::GPUComputeResources>(encoder, limits), limits);
        const bool isReady = plan->Prepare(poisson, rhs, Load(Shader::GridPoisson), Load(Shader::Reduction));
        return isReady ? std::move(plan) : nullptr;
    };
    auto unsupported = capabilities;
    unsupported.Supported = false;
    auto small = capabilities;
    small.MaxStorageBufferBytes = 32;
    Check(prepare(Raven::CreateRef<FakeEncoder>(), unsupported) == nullptr, "poisson unsupported");
    Check(prepare(Raven::CreateRef<FakeEncoder>(), small) == nullptr, "poisson capacity");
    Check(prepare(Raven::CreateRef<FakeEncoder>(FailurePlan{.m_Pipelines = 0}), capabilities) == nullptr, "poisson pipeline");
    Check(prepare(Raven::CreateRef<FakeEncoder>(FailurePlan{.m_Buffers = 3}), capabilities) == nullptr, "poisson buffer");
    const auto encoder = Raven::CreateRef<FakeEncoder>();
    const auto plan = prepare(encoder, capabilities);
    FakeEncoder other;
    Check(plan != nullptr && plan->Record(other, 4) == false, "poisson other encoder");
    Check(plan->Record(*encoder, 4) && plan->GetSolution() != nullptr, "poisson record");
    const auto failing = Raven::CreateRef<FakeEncoder>(FailurePlan{.m_Dispatches = 2});
    const auto failed = prepare(failing, capabilities);
    Check(failed != nullptr && failed->Record(*failing, 4) == false && failed->GetSolution() == nullptr, "poisson partial record");

    Raven::GPUParallelReduction reduction(Raven::CreateRef<Raven::GPUComputeResources>(encoder, capabilities), capabilities);
    Check(reduction.Prepare(Load(Shader::Reduction), 0, Raven::GPUReductionType::Float32, Raven::GPUReductionOperation::Sum) == false,
        "reduction empty input");

    std::array<Numerical::AMRLevel1D, 2> levels{};
    levels[0].m_Values.assign(16, 2.0);
    levels[1].m_FirstParentCell = 4;
    levels[1].m_Values.assign(8, 3.0);
    const auto hierarchy = *Numerical::AMRHierarchy1D::Create(levels, 0.5);
    Check(Numerical::GPUAMRGridResources::Prepare(hierarchy, *encoder, small).has_value() == false, "amr capacity");
    const auto input = Numerical::GPUAMRGridResources::Prepare(hierarchy, *encoder, capabilities);
    Check(input.has_value(), "amr upload");
    Numerical::GPUAMRDiffusion1D mismatch(Raven::CreateRef<Raven::GPUComputeResources>(
        Raven::CreateRef<FakeEncoder>(), capabilities), capabilities);
    Check(mismatch.Prepare(*input, 0.5, 0.75, 0.01, Load(Shader::AMRDiffusion1D)) == false, "amr other encoder");
    Numerical::GPUAMRDiffusion1D diffusion(Raven::CreateRef<Raven::GPUComputeResources>(encoder, capabilities), capabilities);
    Check(diffusion.Prepare(*input, 0.5, 0.75, 0.01, Load(Shader::AMRDiffusion1D)) && diffusion.Record(*encoder), "amr record");

    const std::array<Numerical::GridIndex, 1> tiles{{{0, 0, 0}}};
    const auto sparse = *Numerical::SparseTileGrid::Create({16, 16, 16}, tiles);
    Check(Numerical::GPUSparseGridResources::Prepare(sparse, *encoder, small).has_value() == false, "sparse grid capacity");
    Check(Numerical::GPUSparseGridResources::Prepare(sparse, *encoder, capabilities).has_value(), "sparse grid upload");
}
} // namespace

int main()
{
    // Shaderを絶対パスだけで読めることを確かめるため、何もないフォルダで実行する。
    const auto original = std::filesystem::current_path();
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::temp_directory_path() / ("raven-phs08-" + std::to_string(stamp));
    Check(std::filesystem::create_directory(directory), "create working directory");
    std::filesystem::current_path(directory);

    TestShaderLoading();
    TestSphUnavailable();
    TestSphRuntimeFailure();
    TestSphAdaptiveAndResident();
    TestFields();
    TestNumerical();
    Check(g_LiveObjects == 0, "all GPU objects are released");

    std::filesystem::current_path(original);
    std::filesystem::remove_all(directory);
    std::printf("PHS08 GPU library tests passed\n");
    return 0;
}
