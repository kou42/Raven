#include "GPUBackendComparison.h"

#include "Raven/Physics/Field/SparseSDF.h"
#include "Raven/Physics/Fluid/GPUGridFluid.h"
#include "Raven/Physics/Fluid/GPUSPH.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/Execution/GPUAMRDiffusion1D.h"
#include "Raven/Physics/Numerical/Execution/GPUGridPoisson.h"
#include "Raven/Physics/Numerical/Linear/LinearSolver.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <thread>
#include <vector>

namespace Physics = Raven::ph;
namespace Numerical = Raven::ph::numerical;
using MathVec3 = Raven::math::Vec3;
using Shader = Physics::GPUPhysicsShader;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;
using Encoder = Raven::Ref<Raven::RHIComputeCommandEncoder>;

void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

namespace
{
template <typename Value>
std::vector<Value> Read(const Raven::Ref<Raven::RHIComputeReadback>& ticket)
{
    Check(ticket != nullptr, "readback request");
    std::vector<std::byte> bytes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    auto status = ticket->Poll(bytes);
    while (status == Raven::RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = ticket->Poll(bytes);
    }
    Check(status == Raven::RHIComputeReadbackStatus::Ready, "readback");
    std::vector<Value> values(bytes.size() / sizeof(Value));
    std::memcpy(values.data(), bytes.data(), values.size() * sizeof(Value));
    return values;
}

// 125個の粒子の塊です。固定刻みと可変刻みで同じ入力を使います。
std::vector<Physics::FluidParticle> MakeParticleBlock()
{
    std::vector<Physics::FluidParticle> particles;
    for (int index = 0; index < 125; ++index)
    {
        Physics::FluidParticle particle;
        particle.Position = {0.05f * static_cast<float>(index % 5), 0.05f * static_cast<float>(index / 5 % 5),
            0.05f * static_cast<float>(index / 25)};
        particle.Mass = 0.125f;
        particles.push_back(particle);
    }
    return particles;
}

void TestSph(const GPUBackend& backend)
{
    const auto particles = MakeParticleBlock();
    constexpr float step = 0.001f;
    constexpr std::uint32_t count = 20;
    const Execution::GpuDevice& device = backend.m_SphDevice;
    Execution gpu;
    Execution cpu;
    Check(gpu.Initialize(particles, {}, step, Mode::GPU, &device) && cpu.Initialize(particles, {}, step), "sph initialize");
    Check(gpu.Advance(count, std::chrono::seconds(20)) && cpu.Advance(count), "sph advance");
    Check(gpu.GetBackend() == Execution::Backend::GPU && gpu.GetCompletedSteps() == count, "sph stays on the GPU");
    float positionError = 0.0f;
    float velocityError = 0.0f;
    float movement = 0.0f;
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            const auto& expected = cpu.GetConfirmedParticles()[index];
            const auto& actual = gpu.GetConfirmedParticles()[index];
            positionError = std::max(positionError, std::abs(actual.Position[axis] - expected.Position[axis]));
            velocityError = std::max(velocityError, std::abs(actual.Velocity[axis] - expected.Velocity[axis]));
            movement = std::max(movement, std::abs(expected.Position[axis] - particles[index].Position[axis]));
        }
    }
    std::printf("SPH: position error %.3g, velocity error %.3g, movement %.3g\n", positionError, velocityError, movement);
    Check(movement > 1.0e-3f && positionError < 1.0e-5f && velocityError < 1.0e-3f, "sph matches the CPU");

    // 確定状態を読み戻してCPUへ切り替え、そのまま続けられる。
    Check(gpu.SwitchMode(Mode::CPU) && gpu.Advance(1) && gpu.GetCompletedSteps() == count + 1, "sph switch to the CPU");

    // GPUの近傍格子は開始時の範囲で固定される。箱の境界を使わずに粒子が外へ出ると、結果は採用されず、
    // Autoは最後の確定状態からCPUで計算し直す。密度が足りない2粒子は互いに引き合い、数Stepで格子の外へ出る。
    std::vector<Physics::FluidParticle> pair(2);
    pair[0].Mass = 0.1f;
    pair[1].Mass = 0.1f;
    pair[1].Position = {0.05f, 0.0f, 0.0f};
    Execution automatic;
    Execution reference;
    Check(automatic.Initialize(pair, {}, 0.002f, Mode::Auto, &device) && reference.Initialize(pair, {}, 0.002f), "leaving particles");
    Check(automatic.GetBackend() == Execution::Backend::GPU && automatic.Advance(10, std::chrono::seconds(20)) &&
        reference.Advance(10), "leaving particles advance");
    Check(automatic.GetBackend() == Execution::Backend::CPU &&
        automatic.GetSelectionReason() == Execution::Reason::InvalidSnapshot, "leaving particles fallback");
    Check(automatic.GetConfirmedParticles()[0].Position.x == reference.GetConfirmedParticles()[0].Position.x &&
        automatic.GetCompletedSteps() == 10, "fallback equals the CPU");
}

// 1回の計算を段階ごとに比べます。最後の位置だけでは、途中の違いが小さいうちは見つかりません。
void TestSphStages(const GPUBackend& backend)
{
    auto particles = MakeParticleBlock();
    // 粘性の項も働くように、速度をばらつかせます。
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        particles[index].Velocity = {0.1f * static_cast<float>(index % 3), -0.05f * static_cast<float>(index % 4), 0.0f};
    }
    const Physics::SPHSettings settings;
    constexpr float step = 0.001f;
    Physics::GPUSPH gpu;
    const auto& device = backend.m_SphDevice;
    Check(gpu.PrepareFixedStep(device.m_Encoder, device.m_Capabilities, particles, settings, step, device.m_ShaderSource, false,
        Physics::GPUSPH::Neighborhood::LinkedCell, device.m_ShaderBinaries.get()) == Physics::GPUSPH::PrepareResult::Ready &&
        gpu.DispatchFixedStep(), "sph stages");
    const auto neighborhood = Read<std::byte>(gpu.RequestNeighborhoodReadback());
    const auto readback = gpu.RequestStepReadback();
    const auto state = Read<std::byte>(readback.m_Particles);
    const auto dynamics = Read<std::byte>(readback.m_Dynamics);

    // Clear、Build: すべての粒子が、自分の位置のセルに1回ずつ入る。
    std::vector<std::vector<std::uint32_t>> cells;
    Check(gpu.DecodeNeighborhood(neighborhood, cells), "sph neighborhood");
    const float cellSize = 2.0f * settings.SmoothingRadius;
    for (const auto& cell : cells)
    {
        for (const std::uint32_t index : cell)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                Check(std::floor(particles[index].Position[axis] / cellSize) ==
                    std::floor(particles[cell.front()].Position[axis] / cellSize), "sph cell");
            }
        }
    }

    // Density、Force、Integrate: CPUの1回分と比べる。誤差は、その段階の最大値に対する割合とする。
    std::vector<Physics::FluidParticle> actual = particles;
    Check(Physics::GPUSPH::DecodeStep(state, dynamics, actual), "sph step");
    Execution cpu;
    Check(cpu.Initialize(particles, settings, step) && cpu.Advance(1), "sph stages on the CPU");
    const auto compare = [&](const char* pLabel, auto&& getValue)
    {
        float scale = 0.0f;
        float error = 0.0f;
        for (std::size_t index = 0; index < actual.size(); ++index)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                const float expected = getValue(cpu.GetConfirmedParticles()[index], axis);
                scale = std::max(scale, std::abs(expected));
                error = std::max(error, std::abs(getValue(actual[index], axis) - expected));
            }
        }
        std::printf("SPH stage %s: relative error %.3g\n", pLabel, error / scale);
        Check(scale > 0.0f && error <= 1.0e-5f * scale, pLabel);
    };
    compare("density", [](const auto& particle, int) { return particle.Density; });
    compare("pressure", [](const auto& particle, int) { return particle.Pressure; });
    compare("force", [](const auto& particle, int axis) { return particle.Force[axis]; });
    compare("velocity", [](const auto& particle, int axis) { return particle.Velocity[axis]; });
}

// 速さと加速度の2乗が単精度の範囲を超えても、刻みを正しく選ぶことを確認します。倍精度を使う唯一の経路です。
void TestWideMotion(const GPUBackend& backend)
{
    const auto& device = backend.m_SphDevice;
    Physics::SPHSettings settings;
    settings.MinimumTimeStep = 0.0f;
    settings.SpeedOfSoundScale = 0.0f;
    const auto getFirstTimeStep = [&](const Physics::FluidParticle& particle)
    {
        Physics::GPUSPH gpu;
        Raven::Ref<Raven::RHIComputeTimestamp> timestamp;
        Check(gpu.PrepareAdaptiveFrame(device.m_Encoder, device.m_Capabilities, std::span(&particle, 1), settings, 0.01f,
            device.m_ShaderSource, device.m_ShaderBinaries.get()) == Physics::GPUSPH::PrepareResult::Ready &&
            gpu.DispatchAdaptiveFrame(timestamp), "wide motion");
        Physics::GPUSPH::AdaptiveStatistics statistics;
        Check(Physics::GPUSPH::DecodeAdaptiveStatistics(Read<std::byte>(gpu.RequestAdaptiveStatistics()), statistics),
            "wide motion statistics");
        return statistics.m_MinimumDt;
    };
    const auto isClose = [](float value, double expected)
    {
        return std::abs(static_cast<double>(value) / expected - 1.0) < 1.0e-5;
    };
    Physics::FluidParticle fast;
    fast.Mass = 0.5f;
    fast.Velocity = {3.0e25f, 4.0e25f, 0.0f};
    const float fastStep = getFirstTimeStep(fast);
    Physics::FluidParticle accelerated;
    accelerated.Mass = 0.5f;
    accelerated.Force = {0.0f, 3.0e25f, 4.0e25f};
    const float acceleratedStep = getFirstTimeStep(accelerated);
    std::printf("Wide motion: velocity step %.6g, force step %.6g\n", fastStep, acceleratedStep);
    Check(isClose(fastStep, static_cast<double>(settings.CFLFactor) * settings.SmoothingRadius / 5.0e25), "wide velocity");
    Check(isClose(acceleratedStep, settings.AccelerationTimeStepFactor * std::sqrt(settings.SmoothingRadius / 1.0e26)), "wide force");
}

// 可変刻みは、GPU側で刻みを選びながら1区間を進めます。
void TestAdaptiveSph(const GPUBackend& backend)
{
    const auto particles = MakeParticleBlock();
    constexpr float interval = 0.001f;
    constexpr std::uint32_t count = 20;
    const Execution::Requirements adaptive{Execution::Timing::Adaptive, false};
    // 倍精度のないGPUでは、単精度へ変えずに理由を返す。固定刻みは使える。
    Execution::GpuDevice singlePrecision = backend.m_SphDevice;
    singlePrecision.m_Capabilities.SupportsShaderFloat64 = false;
    Execution unsupported;
    Check(unsupported.Initialize(particles, {}, interval, Mode::Auto, &singlePrecision, adaptive) &&
        unsupported.GetBackend() == Execution::Backend::CPU &&
        unsupported.GetSelectionReason() == Execution::Reason::Unsupported, "adaptive sph needs double precision");
    Check(unsupported.Initialize(particles, {}, interval, Mode::GPU, &singlePrecision), "fixed sph without double precision");
    if (backend.m_Capabilities.SupportsShaderFloat64 == false)
    {
        std::printf("Adaptive SPH: not compared; this device has no double precision\n");
        return;
    }

    Execution cpu;
    Check(cpu.Initialize(particles, {}, interval, Mode::CPU, nullptr, adaptive) && cpu.Advance(count), "adaptive sph on the CPU");
    Execution gpu;
    Check(gpu.Initialize(particles, {}, interval, Mode::GPU, &backend.m_SphDevice, adaptive) &&
        gpu.Advance(count, std::chrono::seconds(20)), "adaptive sph on the GPU");
    float positionError = 0.0f;
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            positionError = std::max(positionError, std::abs(gpu.GetConfirmedParticles()[index].Position[axis] -
                cpu.GetConfirmedParticles()[index].Position[axis]));
        }
    }
    std::printf("Adaptive SPH: position error %.3g\n", positionError);
    Check(positionError < 1.0e-5f, "adaptive sph matches the CPU");
    TestWideMotion(backend);
}

// 近傍格子は開始時の範囲に固定される。粒子が外へ出たら、Autoは最後に確定した状態からCPUで計算し直す。
void TestLeavingGrid(const GPUBackend& backend)
{
    auto particles = MakeParticleBlock();
    particles.front().Velocity = {-50.0f, 0.0f, 0.0f};
    Physics::SPHSettings settings;
    settings.BoundaryEnabled = false;
    constexpr float step = 0.002f;
    constexpr std::uint32_t count = 10;
    Execution cpu;
    Check(cpu.Initialize(particles, settings, step) && cpu.Advance(count), "leaving particle on the CPU");
    Execution automatic;
    Check(automatic.Initialize(particles, settings, step, Mode::Auto, &backend.m_SphDevice) &&
        automatic.GetBackend() == Execution::Backend::GPU && automatic.Advance(count, std::chrono::seconds(20)), "leaving particle");
    Check(automatic.GetBackend() == Execution::Backend::CPU && automatic.GetCompletedSteps() == count, "leaving particle fallback");
    Check(automatic.GetConfirmedParticles()[0].Position.x == cpu.GetConfirmedParticles()[0].Position.x, "leaving particle result");
}

void TestFields(const GPUBackend& backend)
{
    const Encoder& encoder = backend.m_Encoder;
    const Encoder& other = backend.m_OtherEncoder;
    const Physics::DenseSDFGrid grid{{-1.6f, -1.6f, -1.6f}, {0.2f, 0.2f, 0.2f}, {16, 16, 16}};
    const auto source = *Physics::DenseSDFSource::CreateSphere({0.05f, 0.0f, -0.05f}, 1.2f);
    Physics::DenseSDFGenerator generator;
    Check(generator.Prepare(*encoder, backend.m_LoadShader(Shader::DenseSDF), source, grid), "dense prepare");
    Check(generator.Record(*other) == nullptr, "dense other encoder");
    const auto dense = Read<float>(generator.Record(*encoder));
    Check(dense.size() == grid.GetVoxelCount(), "dense size");

    Physics::SparseSDFUpdater updater;
    constexpr float band = 0.3f;
    Check(updater.BeginUpdate(source, grid, band), "sparse begin");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (updater.GetSnapshot() == nullptr)
    {
        Check(updater.PrepareBatch(*encoder, backend.m_LoadShader(Shader::SparseSDF), 4) && updater.RecordBatch(*encoder), "sparse batch");
        auto status = updater.Poll();
        while (status == Physics::SparseSDFUpdateStatus::Pending)
        {
            Check(std::chrono::steady_clock::now() < deadline, "sparse timeout");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = updater.Poll();
        }
        Check(status != Physics::SparseSDFUpdateStatus::Failed, "sparse poll");
    }
    float error = 0.0f;
    std::size_t bandCells = 0;
    std::size_t index = 0;
    for (std::uint32_t z = 0; z < grid.Size[2]; ++z)
    {
        for (std::uint32_t y = 0; y < grid.Size[1]; ++y)
        {
            for (std::uint32_t x = 0; x < grid.Size[0]; ++x)
            {
                const float expected = source.Evaluate(grid.GetCellCenter(x, y, z));
                error = std::max(error, std::abs(dense[index++] - expected));
                float sparse = 0.0f;
                if (updater.GetSnapshot()->TryGetCell({x, y, z}, sparse))
                {
                    error = std::max(error, std::abs(sparse - expected));
                    ++bandCells;
                }
            }
        }
    }
    std::printf("SDF: distance error %.3g, band cells %zu\n", error, bandCells);
    Check(error < 1.0e-5f && bandCells > 0, "sdf matches the CPU");

    // 一様な重力だけの流体では、障害物（距離が負の側）から離れた粒子の速度は g * t になる。
    Physics::GPUGridFluidSettings settings;
    settings.FixedStep = 0.01f;
    settings.Acceleration = {0.0f, -1.0f, 0.0f};
    const std::array<MathVec3, 1> positions{{{0.0f, 0.0f, 0.0f}}};
    const auto obstacle = *Physics::DenseSDFSource::CreateSphere({1.0f, 1.0f, 1.0f}, 0.3f);
    Physics::DenseSDFGenerator boundary;
    Check(boundary.Prepare(*encoder, backend.m_LoadShader(Shader::DenseSDF), obstacle, grid) && boundary.RecordTexture(*encoder), "fluid boundary");
    Physics::GPUGridFluid fluid;
    Check(fluid.Prepare(encoder, backend.m_LoadShader(Shader::GridFluidVelocity), backend.m_LoadShader(Shader::GridFluidParticles), boundary, settings, positions),
        "fluid prepare");
    constexpr int steps = 10;
    for (int step = 0; step < steps; ++step)
    {
        fluid.SimulateFluid(settings.FixedStep);
    }
    Check(fluid.IsReady(), "fluid step");
    const auto particle = Read<Physics::GPUGridFluidParticle>(fluid.RequestParticleReadback()).at(0);
    std::printf("Grid fluid: velocity %.6f, position %.6f\n", particle.VelocityAndFlags[1], particle.PositionAndContacts[1]);
    Check(std::abs(particle.VelocityAndFlags[1] + 0.1f) < 1.0e-5f && particle.PositionAndContacts[1] < -0.004f, "fluid gravity");
}

// 障害物への衝突、粘性、1回の移動量の上限を確認します。CPUの実装がないため、GLSLをOpenGLで実行した値を基準にします。
void TestGridFluidCollision(const GPUBackend& backend)
{
    const Encoder& encoder = backend.m_Encoder;
    const Physics::DenseSDFGrid grid{{-1.6f, -1.6f, -1.6f}, {0.2f, 0.2f, 0.2f}, {16, 16, 16}};
    const auto obstacle = *Physics::DenseSDFSource::CreateSphere({0.05f, 0.0f, -0.05f}, 0.5f);
    Physics::DenseSDFGenerator boundary;
    Check(boundary.Prepare(*encoder, backend.m_LoadShader(Shader::DenseSDF), obstacle, grid) && boundary.RecordTexture(*encoder),
        "collision boundary");
    struct Scenario
    {
        MathVec3 m_Velocity;
        int m_Steps = 0;
    };
    // 2つ目は、1回の移動量が上限を超える速さです。
    constexpr std::array<Scenario, 2> scenarios{{{{1.0f, -0.2f, 0.1f}, 40}, {{300.0f, 0.0f, 0.0f}, 1}}};
    const std::array<MathVec3, 4> positions{{{-0.9f, 0.1f, 0.0f}, {-0.8f, 0.3f, -0.3f}, {-0.6f, -0.2f, 0.2f}, {0.2f, 1.0f, 0.4f}}};
    std::vector<std::array<float, 8>> actual;
    for (const auto& scenario : scenarios)
    {
        Physics::GPUGridFluidSettings settings;
        settings.FixedStep = 0.02f;
        settings.Viscosity = 0.05f;
        settings.InitialVelocity = scenario.m_Velocity;
        Physics::GPUGridFluid fluid;
        Check(fluid.Prepare(encoder, backend.m_LoadShader(Shader::GridFluidVelocity), backend.m_LoadShader(Shader::GridFluidParticles),
            boundary, settings, positions), "collision prepare");
        for (int step = 0; step < scenario.m_Steps; ++step)
        {
            fluid.SimulateFluid(settings.FixedStep);
        }
        for (const auto& particle : Read<Physics::GPUGridFluidParticle>(fluid.RequestParticleReadback()))
        {
            const auto& position = particle.PositionAndContacts;
            const auto& velocity = particle.VelocityAndFlags;
            actual.push_back({position[0], position[1], position[2], position[3], velocity[0], velocity[1], velocity[2], velocity[3]});
        }
    }
    constexpr std::array<std::array<float, 8>, 8> expected{{
        {-0.435708672f, -0.0278528854f, 0.101572633f, 15.0f, 0.068177402f, -0.134431213f, 0.198315769f, 0.0f},
        {-0.327738255f, 0.23912622f, -0.297130167f, 15.0f, 0.156295955f, 0.0949007869f, -0.152148455f, 0.0f},
        {-0.27144748f, -0.267480791f, 0.23452656f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f},
        {0.9977777f, 0.840444207f, 0.479777902f, 0.0f, 0.989703834f, -0.197940812f, 0.0989704058f, 0.0f},
        {-0.443484992f, 0.109357573f, 0.00451473659f, 1.0f, 4.32025146f, 16.2855358f, 7.85726452f, 2.0f},
        {-0.263268411f, 0.313639164f, -0.311267644f, 1.0f, 51.2000046f, 29.6043987f, -24.4568977f, 2.0f},
        {-0.322346866f, -0.211939394f, 0.214995056f, 1.0f, 33.9092369f, -24.6251087f, 30.9274464f, 2.0f},
        {1.30000007f, 1.0f, 0.400000006f, 0.0f, 80.0f, 0.0f, 0.0f, 2.0f}
    }};
    float error = 0.0f;
    for (std::size_t particle = 0; particle < expected.size(); ++particle)
    {
        for (std::size_t component = 0; component < expected[particle].size(); ++component)
        {
            const float scale = std::max(1.0f, std::abs(expected[particle][component]));
            error = std::max(error, std::abs(actual[particle][component] - expected[particle][component]) / scale);
        }
    }
    std::printf("Grid fluid collision: error %.3g\n", error);
    if (error >= 1.0e-4f)
    {
        // どの粒子のどの分岐が違うかを、失敗の出力だけで調べられるようにします。
        for (const auto& values : actual)
        {
            for (const float value : values)
            {
                std::printf(" %.9g", value);
            }
            std::printf("\n");
        }
    }
    Check(error < 1.0e-4f, "grid fluid collision");
}

void TestPoisson(const GPUBackend& backend)
{
    const Encoder& encoder = backend.m_Encoder;
    const auto& capabilities = backend.m_Capabilities;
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
    const auto rhs = *poisson.PrepareRhs(std::vector<double>(poisson.GetSize(), -1.0));
    std::vector<double> expected(poisson.GetSize());
    Numerical::LinearWorkspace workspace;
    Check(Numerical::SolveStatic<Numerical::LinearMethod::JacobiPreconditionedCG>(poisson, rhs, expected, {500, 1e-12},
        workspace).m_Status == Numerical::LinearStatus::Converged, "poisson on the CPU");

    const auto resources = Raven::CreateRef<Raven::GPUComputeResources>(encoder, capabilities);
    Numerical::GPUGridPoisson plan(resources, capabilities);
    Check(plan.Prepare(poisson, rhs, backend.m_LoadShader(Shader::GridPoisson), backend.m_LoadShader(Shader::Reduction)) && plan.Record(*encoder, 256), "poisson");
    Check(encoder->Barrier(Raven::RHIComputeConsumer::BufferReadback), "poisson barrier");
    const auto actual = Read<float>(encoder->RequestBufferReadback(plan.GetSolution(), 0, expected.size() * sizeof(float)));
    const auto residual = Read<float>(encoder->RequestBufferReadback(plan.GetMaximumResidual(), 0, sizeof(float))).at(0);
    double error = 0.0;
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        error = std::max(error, std::abs(actual[index] - expected[index]));
    }
    std::printf("Poisson: error %.3g, residual %.3g\n", error, residual);
    // 許容値は、既存のGPU統合テスト（GPUParallelReductionIntegrationTests.cpp）と同じ。
    Check(error < 2e-4 && residual < 5e-4f, "poisson matches the CPU");

    std::vector<float> values(1000);
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        values[index] = static_cast<float>(index);
    }
    Raven::GPUParallelReduction reduction(resources, capabilities);
    const auto input = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
    Check(reduction.Prepare(backend.m_LoadShader(Shader::Reduction), 1000, Raven::GPUReductionType::Float32, Raven::GPUReductionOperation::Sum) &&
        reduction.PrepareScratch() && reduction.Record(*encoder, input) &&
        encoder->Barrier(Raven::RHIComputeConsumer::BufferReadback), "reduction");
    Check(Read<float>(encoder->RequestBufferReadback(reduction.GetResult(), 0, sizeof(float))).at(0) == 499500.0f, "reduction sum");
}

void TestAMR(const GPUBackend& backend)
{
    const Encoder& encoder = backend.m_Encoder;
    const auto& capabilities = backend.m_Capabilities;
    std::array<Numerical::AMRLevel1D, 2> levels{};
    levels[1].m_FirstParentCell = 8;
    for (int index = 0; index < 32; ++index)
    {
        levels[0].m_Values.push_back(2.0 + std::sin(0.17 * index));
        levels[1].m_Values.push_back(4.0 + std::cos(0.11 * index));
    }
    auto cpu = *Numerical::AMRHierarchy1D::Create(levels, 0.5);
    const auto input = Numerical::GPUAMRGridResources::Prepare(cpu, *encoder, capabilities);
    Check(input.has_value() && cpu.Advance(0.75, 0.01).has_value(), "amr input");
    Numerical::GPUAMRDiffusion1D plan(Raven::CreateRef<Raven::GPUComputeResources>(encoder, capabilities), capabilities);
    Check(plan.Prepare(*input, 0.5, 0.75, 0.01, backend.m_LoadShader(Shader::AMRDiffusion1D)) && plan.Record(*encoder) &&
        encoder->Barrier(Raven::RHIComputeConsumer::BufferReadback), "amr");
    const auto actual = Read<float>(encoder->RequestBufferReadback(plan.GetResult(), 0, plan.GetResultBytes()));
    double error = 0.0;
    std::size_t offset = 0;
    for (const auto& level : cpu.GetLevels())
    {
        for (const double value : level.m_Values)
        {
            error = std::max(error, std::abs(actual[offset++] - value));
        }
    }
    std::printf("AMR: error %.3g\n", error);
    Check(error < 1e-5, "amr matches the CPU");
}
} // namespace

void RunGPUBackendComparison(const GPUBackend& backend)
{
    TestSph(backend);
    TestSphStages(backend);
    TestAdaptiveSph(backend);
    TestLeavingGrid(backend);
    TestFields(backend);
    TestGridFluidCollision(backend);
    TestPoisson(backend);
    TestAMR(backend);
}
