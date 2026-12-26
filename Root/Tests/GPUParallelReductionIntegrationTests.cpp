#include "Raven/Renderer/Compute/GPUParallelReduction.h"
#include "Raven/Physics/Numerical/Execution/GPUGridPoisson.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/Execution/GPUAMRDiffusion1D.h"
#include "Raven/Physics/Numerical/Execution/GPUAMRGridResources.h"
#include "Raven/Physics/Numerical/Execution/GPUSparseGridResources.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Numerical/NumericalConservation.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Renderer/RHI/RHIShaderBinaryLoader.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string_view>
#include <thread>

bool LoadComputeTestShader(Raven::RHIBackend backend, const std::string& sourceName,
    const std::string& binaryName, Raven::RHIComputePipelineSpecification& shader)
{
    using namespace Raven;
    if (backend == RHIBackend::OpenGL)
    {
        std::ifstream file("Raven/Assets/Shaders/Compute/" + sourceName + ".comp", std::ios::binary);
        shader.OpenGLSource.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        constexpr std::string_view groupInclude = "#include \"HistogramGroup.inc\"";
        const auto include = shader.OpenGLSource.find(groupInclude);
        if (include != std::string::npos)
        {
            std::ifstream helper("Raven/Assets/Shaders/Compute/HistogramGroup.inc", std::ios::binary);
            const std::string source{std::istreambuf_iterator<char>(helper), std::istreambuf_iterator<char>()};
            if (source.empty())
            {
                return false;
            }
            shader.OpenGLSource.replace(include, groupInclude.size(), source);
        }
        return shader.OpenGLSource.empty() == false;
    }
    const bool isDX12 = backend == RHIBackend::DirectX12;
    RHIShaderBinary binary;
    if (RHIShaderBinaryLoader::LoadForBackend("../Tests/x64/ComputeShaders/" + binaryName +
        (isDX12 ? ".dxil" : ".spv"), backend, binary, isDX12 ? "CSMain" : "main") == false)
    {
        return false;
    }
    if (isDX12)
    {
        shader.DirectX12Bytecode.resize(binary.Code.size());
        std::memcpy(shader.DirectX12Bytecode.data(), binary.Code.data(), binary.Code.size());
    }
    else
    {
        shader.VulkanSpirv.resize(binary.Code.size() / sizeof(std::uint32_t));
        std::memcpy(shader.VulkanSpirv.data(), binary.Code.data(), binary.Code.size());
    }
    return true;
}

namespace
{
using namespace Raven;

bool Check(bool passed, const char* pLabel)
{
    if (passed == false)
    {
        std::cerr << "[FAIL] Reduction: " << pLabel << '\n';
    }
    return passed;
}

struct TestCase
{
    GPUReductionType m_Type;
    std::vector<std::uint32_t> m_Values;
    std::uint32_t m_MaxGroups = std::numeric_limits<std::uint32_t>::max();
};

bool Compare(const TestCase& test, GPUReductionOperation operation, std::uint32_t result)
{
    if (test.m_Type == GPUReductionType::Uint32)
    {
        auto expected = operation == GPUReductionOperation::Min ? std::numeric_limits<std::uint32_t>::max() : 0u;
        for (const auto value : test.m_Values)
        {
            switch (operation)
            {
            case GPUReductionOperation::Sum: expected += value; break;
            case GPUReductionOperation::Min: expected = std::min(expected, value); break;
            case GPUReductionOperation::Max: expected = std::max(expected, value); break;
            }
        }
        return result == expected;
    }
    const auto actual = std::bit_cast<float>(result);
    if (std::ranges::any_of(test.m_Values, [](std::uint32_t bits) { return std::isnan(std::bit_cast<float>(bits)); }))
    {
        return result == 0x7fc00000u;
    }
    const double infinity = std::numeric_limits<double>::infinity();
    double expected = operation == GPUReductionOperation::Min ? infinity : 0.0;
    if (operation == GPUReductionOperation::Max)
    {
        expected = -infinity;
    }
    double absoluteSum = 0.0;
    for (const auto bits : test.m_Values)
    {
        const double value = std::bit_cast<float>(bits);
        switch (operation)
        {
        case GPUReductionOperation::Sum:
            expected += value;
            absoluteSum += std::abs(value);
            break;
        case GPUReductionOperation::Min:
            if (value < expected || (value == 0.0 && expected == 0.0 && std::signbit(value)))
            {
                expected = value;
            }
            break;
        case GPUReductionOperation::Max:
            if (value > expected || (value == 0.0 && expected == 0.0 && std::signbit(value) == false))
            {
                expected = value;
            }
            break;
        }
    }
    if (std::isnan(expected))
    {
        return result == 0x7fc00000u;
    }
    const auto rounded = static_cast<float>(expected);
    if (operation != GPUReductionOperation::Sum)
    {
        return result == std::bit_cast<std::uint32_t>(rounded);
    }
    if (std::isinf(rounded))
    {
        return actual == rounded;
    }
    return std::isfinite(actual) && std::abs(actual - expected) <= 1e-6 + 1e-5 * absoluteSum;
}

std::vector<TestCase> MakeCases()
{
    std::vector<TestCase> cases;
    for (const auto count : {1u, 63u, 64u, 65u, 4097u, 1048576u})
    {
        std::vector<std::uint32_t> integers(count);
        std::vector<std::uint32_t> floats(count);
        for (std::uint32_t index = 0; index < count; ++index)
        {
            integers[index] = (index & 1u) == 0u ? 0xffffffffu - index : index;
            floats[index] = std::bit_cast<std::uint32_t>(static_cast<float>(static_cast<int>(index % 101) - 49) / 37.0f);
        }
        cases.push_back({GPUReductionType::Uint32, std::move(integers)});
        cases.push_back({GPUReductionType::Float32, std::move(floats)});
    }
    cases.push_back({GPUReductionType::Uint32, std::vector<std::uint32_t>(257, 11), 2});
    cases.back().m_Values.back() = 1024;
    cases.push_back({GPUReductionType::Float32, {0x80000000u, 0u}});
    cases.push_back({GPUReductionType::Float32, {0x7f800000u, 0xff800000u}});
    cases.push_back({GPUReductionType::Float32, {0x7f7fffffu, 0x7f7fffffu}});
    cases.push_back({GPUReductionType::Float32, std::vector<std::uint32_t>(65, 0x3f800000u)});
    cases.back().m_Values.back() = 0x7fc01234u;
    return cases;
}
} // namespace

bool RunReductionCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    RHIComputePipelineSpecification shader;
    const auto encoder = device.CreateComputeCommandEncoder();
    if (Check(encoder != nullptr && LoadComputeTestShader(device.GetBackend(), "Reduction", "Reduction", shader),
        "encoder and shader") == false)
    {
        return false;
    }
    const auto caps = device.QueryComputeCapabilities();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    GPUParallelReduction invalid(resources, caps);
    if (Check(invalid.Prepare(shader, 0, GPUReductionType::Uint32, GPUReductionOperation::Sum) == false &&
        encoder->GetStatistics().Dispatches == 0, "empty input is rejected") == false)
    {
        return false;
    }

    struct Work
    {
        Ref<GPUParallelReduction> m_Reduction;
        Ref<RHIComputeResource> m_Input;
        const TestCase* m_pTest;
        GPUReductionOperation m_Operation;
        Ref<RHIComputeReadback> m_Ticket;
    };
    const auto cases = MakeCases();
    auto work = CreateRef<std::vector<Work>>();
    auto consumer = CreateRef<GPUParallelReduction>(resources, caps);
    if (Check(consumer->Prepare(shader, 1, GPUReductionType::Uint32, GPUReductionOperation::Max) &&
        consumer->PrepareScratch(), "prepare downstream GPU consumer") == false)
    {
        return false;
    }
    for (const auto& test : cases)
    {
        const auto input = encoder->CreateStorageBuffer(test.m_Values.size() * sizeof(std::uint32_t), test.m_Values.data());
        for (const auto operation : {GPUReductionOperation::Sum, GPUReductionOperation::Min, GPUReductionOperation::Max})
        {
            auto limits = caps;
            limits.MaxGroups[0] = std::min(limits.MaxGroups[0], test.m_MaxGroups);
            auto plan = CreateRef<GPUParallelReduction>(resources, limits);
            if (Check(input != nullptr && plan->Prepare(shader, static_cast<std::uint32_t>(test.m_Values.size()),
                test.m_Type, operation) && plan->PrepareScratch(), "prepare Reduction case") == false)
            {
                return false;
            }
            work->push_back({std::move(plan), input, &test, operation, nullptr});
        }
    }

    const auto record = [work, consumer](RHIComputeCommandEncoder& commands)
    {
        for (auto& item : *work)
        {
            if (item.m_Reduction->Record(commands, item.m_Input) == false)
            {
                return false;
            }
        }
        // 最後の結果を GPU 上で再利用し、後段の結果だけをテスト用に読む。
        if (consumer->Record(commands, work->front().m_Reduction->GetResult()) == false ||
            commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
        {
            return false;
        }
        for (auto& item : *work)
        {
            const auto& result = &item == &work->front() ? consumer->GetResult() : item.m_Reduction->GetResult();
            item.m_Ticket = commands.RequestBufferReadback(result, 0, sizeof(std::uint32_t));
            if (item.m_Ticket == nullptr)
            {
                return false;
            }
        }
        return true;
    };
    const bool isSubmitted = pFrame == nullptr ? record(*encoder) :
        encoder->QueueFrame(record) && pFrame->BeginFrame() == RHIFrameResult::Success &&
        pFrame->EndFrame() == RHIFrameResult::Success && pFrame->Present() != RHIFrameResult::FatalError &&
        pFrame->Resize(320, 240);
    if (Check(isSubmitted, "record, submit and retire Frame") == false)
    {
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (const auto& item : *work)
    {
        std::vector<std::byte> bytes;
        auto status = item.m_Ticket->Poll(bytes);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = item.m_Ticket->Poll(bytes);
        }
        std::uint32_t result = 0;
        if (Check(status == RHIComputeReadbackStatus::Ready && bytes.size() == sizeof(result), "read result") == false)
        {
            return false;
        }
        std::memcpy(&result, bytes.data(), bytes.size());
        if (Compare(*item.m_pTest, item.m_Operation, result) == false)
        {
            std::cerr << "[FAIL] reduction count=" << item.m_pTest->m_Values.size()
                << " type=" << static_cast<unsigned>(item.m_pTest->m_Type)
                << " operation=" << static_cast<unsigned>(item.m_Operation) << " result=" << result << '\n';
            return false;
        }
    }
    const auto stats = encoder->GetStatistics();
    std::cout << pBackend << " reduction cases=" << work->size() << " dispatches=" << stats.Dispatches
        << " pipelines=" << stats.Pipelines << " readbacks=" << stats.Readbacks << '\n';
    return Check(stats.Pipelines == 1 && stats.Readbacks == work->size(), "reuse pipeline and read only test outputs");
}

namespace
{
class ComputeFailureEncoder final : public RHIComputeCommandEncoder
{
public:
    Ref<RHIComputePipeline> CreatePipeline(const RHIComputePipelineSpecification&) override
    {
        return CreateRef<RHIComputePipeline>();
    }
    Ref<RHIComputeResource> CreateStorageBuffer(std::size_t, const void*) override
    {
        ++m_StorageAttempts;
        if (m_StorageAttempts == m_FailAllocation)
        {
            return nullptr;
        }
        auto buffer = CreateRef<RHIComputeResource>();
        if (m_StorageAttempts == 1)
        {
            m_FirstBuffer = buffer;
        }
        return buffer;
    }
    Ref<RHIComputeResource> CreateStorageImage3D(const RHIComputeExtent&) override { return nullptr; }
    bool Dispatch(const Ref<RHIComputePipeline>&, std::span<const RHIComputeBinding>, const RHIComputeExtent&) override
    {
        ++m_Statistics.Dispatches;
        return true;
    }
    bool Barrier(RHIComputeConsumer) override { return false; }
    Ref<RHIComputeReadback> RequestBufferReadback(const Ref<RHIComputeResource>&, std::size_t, std::size_t) override
    {
        return nullptr;
    }
    bool CanPrepareResources() const override { return true; }

    std::size_t m_StorageAttempts = 0;
    std::size_t m_FailAllocation = 3;
    std::weak_ptr<RHIComputeResource> m_FirstBuffer;
};

bool CheckPoissonFailureLifecycle(const Raven::ph::numerical::PoissonOperator& op, std::span<const double> rhs,
    const RHIComputeCapabilities& caps)
{
    auto encoder = CreateRef<ComputeFailureEncoder>();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    Raven::ph::numerical::GPUGridPoisson plan(resources, caps);
    if (plan.Record(*encoder, 1) || plan.Prepare(op, rhs, {}, {}) || encoder->m_StorageAttempts < 3 ||
        encoder->m_FirstBuffer.expired() == false || plan.GetUploadBytes() != 0 ||
        plan.GetSolution() != nullptr || plan.GetMaximumResidual() != nullptr)
    {
        return false;
    }
    encoder->m_FailAllocation = 0;
    ComputeFailureEncoder wrongEncoder;
    if (plan.Prepare(op, rhs, {}, {}) == false || plan.GetUploadBytes() == 0 ||
        plan.Record(wrongEncoder, 1) || encoder->GetStatistics().Dispatches != 0 ||
        plan.Record(*encoder, 1) || encoder->GetStatistics().Dispatches != 1)
    {
        return false;
    }
    // 最初の Dispatch 後に Barrier が失敗した計画は、結果を公開せず再記録も拒否する。
    return plan.GetSolution() == nullptr && plan.GetMaximumResidual() == nullptr &&
        plan.Record(*encoder, 1) == false && plan.Prepare(op, rhs, {}, {}) == false &&
        encoder->GetStatistics().Dispatches == 1;
}

bool RunGridPoissonCase(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame,
    bool useReference)
{
    using namespace Raven;
    using namespace Raven::ph::numerical;
    const GridIndex extent = useReference ? GridIndex{ 2, 2, 1 } : GridIndex{ 7, 5, 3 };
    const GridPosition spacing{ 1.0 / extent[0], 0.25, 0.5 };
    const auto geometry = *GridGeometry::Create({}, spacing, extent);
    const auto x = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::X);
    const auto y = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::Y);
    const auto z = *GridLayout::Create(geometry, GridPlacement::FaceCentered, GridAxis::Z);
    std::vector<double> ax(x.GetSampleCount(), 1.0);
    const std::vector<double> ay(y.GetSampleCount(), 1.0);
    const std::vector<double> az(z.GetSampleCount(), 1.0);
    if (useReference == false)
    {
        for (std::size_t i = 0; i < ax.size(); ++i)
        {
            ax[i] += static_cast<double>(i % x.GetExtent()[0]) * spacing[0];
        }
    }
    const VectorGridView coefficients{ *ScalarGridView::Create(ax, x), *ScalarGridView::Create(ay, y),
        *ScalarGridView::Create(az, z) };
    GridBoundary boundary{};
    boundary[1] = { { GridBoundaryType::Periodic }, { GridBoundaryType::Periodic } };
    if (useReference == false)
    {
        boundary[0] = { { GridBoundaryType::Dirichlet, 2.0 }, { GridBoundaryType::Dirichlet, 3.0 } };
    }
    const auto op = PoissonOperator::Create(geometry, coefficients, boundary,
        useReference ? std::optional<double>(1.5) : std::nullopt);
    if (op.has_value() == false)
    {
        return false;
    }
    const auto count = op->GetSize();
    const std::vector<double> source(count, useReference ? 0.0 : -1.0);
    const auto rhs = op->PrepareRhs(source);
    LinearWorkspace cpuWorkspace;
    std::vector<double> cpu(count);
    if (rhs.has_value() == false || SolveStatic<LinearMethod::JacobiPreconditionedCG>(*op,
        *rhs, cpu, { 500, 1e-12 }, cpuWorkspace).m_Status != LinearStatus::Converged)
    {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        const double exact = useReference ? 1.5 : 2.0 + (i % extent[0] + 0.5) * spacing[0];
        if (std::abs(cpu[i] - exact) > 1e-9)
        {
            return false;
        }
    }

    constexpr double acceptedError = 2e-4;
    constexpr double acceptedResidual = 5e-4;
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    std::array<double, 5> cpuSamples{};
    std::vector<double> matchedCpu(count);
    LinearSolveResult cpuResult;
    double matchedCpuError = 0.0;
    for (std::size_t sample = 0; sample <= cpuSamples.size(); ++sample)
    {
        std::fill(matchedCpu.begin(), matchedCpu.end(), 0.0);
        const auto start = Clock::now();
        // L2 残差を抑えることで、共通の最大絶対残差の上限も保証する。
        cpuResult = SolveStatic<LinearMethod::JacobiPreconditionedCG>(*op, *rhs, matchedCpu,
            { 500, 0.0, acceptedResidual * 0.99 }, cpuWorkspace);
        const auto duration = Clock::now() - start;
        if (cpuResult.m_Status != LinearStatus::Converged)
        {
            return false;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            matchedCpuError = std::max(matchedCpuError, std::abs(matchedCpu[i] - cpu[i]));
        }
        if (sample > 0)
        {
            cpuSamples[sample - 1] = Milliseconds(duration).count();
        }
    }
    if (matchedCpuError >= acceptedError)
    {
        return false;
    }
    std::ranges::sort(cpuSamples);

    const auto caps = device.QueryComputeCapabilities();
    if (Check(CheckPoissonFailureLifecycle(*op, *rhs, caps), "Poisson failure lifecycle") == false)
    {
        return false;
    }
    const auto encoder = device.CreateComputeCommandEncoder();
    RHIComputePipelineSpecification stencil;
    RHIComputePipelineSpecification reduction;
    if (encoder == nullptr || LoadComputeTestShader(device.GetBackend(), "GridPoisson", "GridPoisson", stencil) == false ||
        LoadComputeTestShader(device.GetBackend(), "Reduction", "Reduction", reduction) == false)
    {
        return false;
    }
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    auto plan = CreateRef<GPUGridPoisson>(resources, caps);
    const std::uint32_t iterations = useReference ? 257 : 256;
    const auto initial = encoder->GetStatistics();
    if (plan->Prepare(*op, std::span<const double>(*rhs).first(count - 1), stencil, reduction) ||
        plan->Prepare(*op, *rhs, std::move(stencil), std::move(reduction)) == false)
    {
        return false;
    }
    const auto residentBytes = encoder->GetStatistics().BufferBytes - initial.BufferBytes;
    const auto uploadBytes = plan->GetUploadBytes();
    const auto valueBytes = count * sizeof(float);
    struct Output
    {
        Ref<RHIComputeReadback> m_Values;
        Ref<RHIComputeReadback> m_Residual;
        Ref<RHIComputeTimestamp> m_Time;
        std::uint64_t m_ReadbacksDuringSolve = 0;
        std::uint64_t m_Dispatches = 0;
        std::uint64_t m_StorageBarriers = 0;
    };
    auto output = CreateRef<Output>();
    {
        const auto record = [plan, output, valueBytes, iterations](RHIComputeCommandEncoder& commands)
        {
            const auto before = commands.GetStatistics();
            const bool recorded = commands.MeasureGpuWork([&](RHIComputeCommandEncoder& measured)
            {
                return plan->Record(measured, iterations);
            }, output->m_Time);
            const auto after = commands.GetStatistics();
            output->m_ReadbacksDuringSolve = after.Readbacks - before.Readbacks;
            output->m_Dispatches = after.Dispatches - before.Dispatches;
            output->m_StorageBarriers = after.BarrierCalls - before.BarrierCalls;
            if (recorded == false || output->m_ReadbacksDuringSolve != 0 ||
                output->m_Dispatches < iterations + 2 || output->m_StorageBarriers != output->m_Dispatches ||
                plan->Record(commands, iterations) || commands.GetStatistics().Dispatches != after.Dispatches ||
                commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
            {
                return false;
            }
            output->m_Values = commands.RequestBufferReadback(plan->GetSolution(), 0, valueBytes);
            output->m_Residual = commands.RequestBufferReadback(plan->GetMaximumResidual(), 0, sizeof(float));
            return output->m_Values != nullptr && output->m_Residual != nullptr;
        };
        const bool submitted = pFrame == nullptr ? record(*encoder) :
            encoder->QueueFrame(record) && pFrame->BeginFrame() == RHIFrameResult::Success &&
            pFrame->EndFrame() == RHIFrameResult::Success && pFrame->Present() != RHIFrameResult::FatalError &&
            pFrame->Resize(320, 240);
        if (submitted == false)
        {
            return false;
        }
    }
    // 計画を解放しても、チケットが完了まで Readback の寿命を保持する。
    plan.reset();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    const auto read = [&](const Ref<RHIComputeReadback>& ticket, void* pDestination, std::size_t size)
    {
        std::vector<std::byte> bytes;
        auto status = ticket->Poll(bytes);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = ticket->Poll(bytes);
        }
        if (status != RHIComputeReadbackStatus::Ready || bytes.size() != size)
        {
            return false;
        }
        std::memcpy(pDestination, bytes.data(), size);
        return true;
    };
    std::vector<float> gpu(count);
    float gpuResidual = 0.0f;
    if (read(output->m_Values, gpu.data(), valueBytes) == false ||
        read(output->m_Residual, &gpuResidual, sizeof(gpuResidual)) == false)
    {
        return false;
    }
    double timeNs = 0.0;
    auto timeStatus = output->m_Time != nullptr ? output->m_Time->Poll(timeNs) : RHIComputeReadbackStatus::Failed;
    while (timeStatus == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        timeStatus = output->m_Time->Poll(timeNs);
    }
    const bool hasTime = timeStatus == RHIComputeReadbackStatus::Ready;
    const auto stats = encoder->GetStatistics();
    double maximumError = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (std::isfinite(gpu[i]) == false)
        {
            return false;
        }
        maximumError = std::max(maximumError, std::abs(gpu[i] - cpu[i]));
    }
    std::vector<double> converted(gpu.begin(), gpu.end());
    std::vector<double> applied(count);
    if (op->Apply(converted, applied) == false)
    {
        return false;
    }
    double cpuResidual = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        cpuResidual = std::max(cpuResidual, std::abs(applied[i] - (*rhs)[i]));
    }
    std::cout << pBackend << " grid_poisson cells=" << count << " iterations=" << iterations << " error=" << maximumError
        << " gpu_residual=" << gpuResidual << " cpu_residual=" << cpuResidual << " gpu_ms=";
    if (hasTime)
    {
        std::cout << timeNs / 1e6;
    }
    else
    {
        std::cout << "unavailable";
    }
    std::cout << " upload_bytes=" << uploadBytes << " readback_bytes=" << stats.ReadbackBytes - initial.ReadbackBytes
        << " pending_readbacks=" << output->m_ReadbacksDuringSolve << " logical_buffer_bytes=" << residentBytes
        << " dispatches=" << output->m_Dispatches << " storage_barriers=" << output->m_StorageBarriers
        << " cpu_ms=" << cpuSamples[cpuSamples.size() / 2] << " cpu_iterations=" << cpuResult.m_Iterations
        << " cpu_l2=" << cpuResult.m_ResidualNorm << " cpu_error=" << matchedCpuError << '\n';
    return maximumError < acceptedError && std::isfinite(gpuResidual) && gpuResidual < acceptedResidual &&
        cpuResidual < acceptedResidual &&
        std::abs(gpuResidual - cpuResidual) < 2e-4 && stats.Readbacks - initial.Readbacks == 2 &&
        stats.ReadbackBytes - initial.ReadbackBytes == valueBytes + sizeof(float);
}
} // namespace

// 読み戻しの状態を、総量の判定で使う完了状態に変えます。
Raven::ph::numerical::NumericalCompletion ToNumericalCompletion(Raven::RHIComputeReadbackStatus status)
{
    using Completion = Raven::ph::numerical::NumericalCompletion;
    switch (status)
    {
    case Raven::RHIComputeReadbackStatus::Ready:
        return Completion::Ready;
    case Raven::RHIComputeReadbackStatus::Failed:
        return Completion::Failed;
    case Raven::RHIComputeReadbackStatus::Pending:
        break;
    }
    return Completion::Pending;
}

bool RunAMRDiffusionCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    using namespace Raven::ph::numerical;
    constexpr double width = 0.5;
    constexpr double dt = 0.01;
    constexpr double diffusivity = 0.75;
    std::array<AMRLevel1D, 2> levels{};
    levels[1].m_FirstParentCell = 16;
    for (std::size_t i = 0; i < 72; ++i)
    {
        levels[0].m_Values.push_back(2.0 + std::sin(0.17 * static_cast<double>(i)));
    }
    for (std::size_t i = 0; i < 80; ++i)
    {
        levels[1].m_Values.push_back(4.0 + std::cos(0.11 * static_cast<double>(i)));
    }
    auto cpu = AMRHierarchy1D::Create(levels, width);
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto caps = device.QueryComputeCapabilities();
    RHIComputePipelineSpecification shader;
    if (cpu.has_value() == false || encoder == nullptr ||
        LoadComputeTestShader(device.GetBackend(), "AMRDiffusion1D", "AMRDiffusion1D", shader) == false)
    {
        return false;
    }
    const auto initial = GPUAMRGridResources::Prepare(*cpu, *encoder, caps);
    const auto mock = CreateRef<ComputeFailureEncoder>();
    mock->m_FailAllocation = 0;
    const auto mockInput = GPUAMRGridResources::Prepare(*cpu, *mock, caps);
    auto failed = GPUAMRDiffusion1D(CreateRef<GPUComputeResources>(mock, caps), caps);
    if (initial.has_value() == false || mockInput.has_value() == false ||
        failed.Prepare(*mockInput, width, diffusivity, 1.0, shader) ||
        failed.Prepare(*mockInput, width, diffusivity, dt, shader) == false ||
        failed.Record(*encoder) || failed.Record(*mock) || failed.GetResult() != nullptr ||
        failed.GetResultBytes() != 0 || failed.Record(*mock) || mock->GetStatistics().Dispatches != 1)
    {
        return Check(false, "AMR invalid timestep and partial record lifecycle");
    }

    const auto mass = [&](std::span<const AMRLevel1D> hierarchy)
    {
        const auto& parent = hierarchy.front().m_Values;
        const auto& child = hierarchy.back();
        const auto first = child.m_FirstParentCell;
        const auto past = first + child.m_Values.size() / 2;
        double total = 0.0;
        for (std::size_t i = 0; i < parent.size(); ++i)
        {
            if (i < first || i >= past)
            {
                total += width * parent[i];
            }
        }
        for (double value : child.m_Values)
        {
            total += (width * 0.5) * value;
        }
        return total;
    };
    const auto initialMass = mass(cpu->GetLevels());
    // PSI10A: 被覆セルを除いた総量を、上の計算とは別の関数で求めます。許容値は既存の integral_drift と同じです。
    constexpr double totalTolerance = 2e-5;
    NumericalBalanceInput balance;
    balance.m_Before = ComputeAMRTotal(cpu->GetLevels(), width);
    balance.m_Expected = { 1, initial->GetTime() + dt };
    balance.m_Exchange = { NumericalTotalStatus::Evaluated, 0.0, 0.0 };
    balance.m_Tolerance = { totalTolerance, 0.0 };
    const auto cpuFlux = cpu->Advance(diffusivity, dt);
    auto plan = CreateRef<GPUAMRDiffusion1D>(CreateRef<GPUComputeResources>(encoder, caps), caps);
    if (cpuFlux.has_value() == false || plan->Prepare(*initial, width, diffusivity, dt, shader) == false)
    {
        return false;
    }

    const auto output = CreateRef<Ref<RHIComputeReadback>>();
    const bool submitted = [&]()
    {
        const auto record = [plan, output](RHIComputeCommandEncoder& commands)
        {
            const auto before = commands.GetStatistics();
            if (plan->Record(commands) == false)
            {
                return false;
            }
            const auto after = commands.GetStatistics();
            if (after.Dispatches - before.Dispatches != 3 || after.BarrierCalls - before.BarrierCalls != 3 ||
                before.Readbacks != after.Readbacks || plan->Record(commands) ||
                commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
            {
                return false;
            }
            *output = commands.RequestBufferReadback(plan->GetResult(), 0, plan->GetResultBytes());
            return *output != nullptr;
        };
        return pFrame == nullptr ? record(*encoder) :
            encoder->QueueFrame(record) && pFrame->BeginFrame() == RHIFrameResult::Success &&
            pFrame->EndFrame() == RHIFrameResult::Success && pFrame->Present() != RHIFrameResult::FatalError;
    }();
    plan.reset();
    if (submitted == false || (pFrame != nullptr && pFrame->Resize(320, 240) == false))
    {
        return false;
    }
    std::vector<std::byte> bytes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    auto status = (*output)->Poll(bytes);
    std::size_t pendingPolls = 0;
    while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        // N09: 結果が届くまでは未評価です。以前の総量で合格にしません。
        ++pendingPolls;
        balance.m_After = { ToNumericalCompletion(status), balance.m_Expected, balance.m_Before };
        const auto pending = EvaluateNumericalBalance(balance);
        if (pending.m_Verdict != ph::conservation::ConservationVerdict::NotEvaluated ||
            pending.m_Reason != NumericalBalanceReason::ResultPending)
        {
            return Check(false, "AMR pending total is not evaluated");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = (*output)->Poll(bytes);
    }
    if (status != RHIComputeReadbackStatus::Ready || bytes.size() != initial->GetValueBytes() + 2 * sizeof(float))
    {
        return false;
    }

    std::vector<float> values(bytes.size() / sizeof(float));
    std::memcpy(values.data(), bytes.data(), bytes.size());
    auto gpu = levels;
    std::size_t offset = 0;
    double maxError = 0.0;
    for (std::size_t level = 0; level < gpu.size(); ++level)
    {
        for (std::size_t i = 0; i < gpu[level].m_Values.size(); ++i)
        {
            const double value = values[offset++];
            if (std::isfinite(value) == false)
            {
                return false;
            }
            gpu[level].m_Values[i] = value;
            maxError = std::max(maxError, std::abs(value - cpu->GetLevels()[level].m_Values[i]));
        }
    }
    const double drift = std::abs(mass(gpu) - initialMass);
    // N08: 読み戻した世代の総量を判定します。
    balance.m_After = { ToNumericalCompletion(status), balance.m_Expected, ComputeAMRTotal(gpu, width) };
    const auto total = EvaluateNumericalBalance(balance);
    if (total.m_Verdict != ph::conservation::ConservationVerdict::Pass)
    {
        return Check(false, "AMR total after readback");
    }
    // N09: 同じ値でも、更新前の時刻や次の世代の結果としては評価しません。
    auto stale = balance;
    stale.m_After.m_Stamp.m_Time = initial->GetTime();
    auto next = balance;
    next.m_Expected.m_Generation = 2;
    for (const auto& input : { stale, next })
    {
        const auto result = EvaluateNumericalBalance(input);
        if (result.m_Verdict != ph::conservation::ConservationVerdict::NotEvaluated ||
            result.m_Reason != NumericalBalanceReason::StampMismatch)
        {
            return Check(false, "AMR stale total is not evaluated");
        }
    }
    const auto& child = gpu[1];
    for (std::size_t i = 0; i < child.m_Values.size() / 2; ++i)
    {
        if (std::abs(gpu[0].m_Values[child.m_FirstParentCell + i] -
            0.5 * (child.m_Values[2 * i] + child.m_Values[2 * i + 1])) > 1e-6)
        {
            return false;
        }
    }
    std::cout << pBackend << " amr_diffusion max_error=" << maxError << " integral_drift=" << drift
        << " left_flux=" << values[offset] << " right_flux=" << values[offset + 1]
        << " total_residual=" << *total.m_Residual << " pending_polls=" << pendingPolls << '\n';
    return maxError < 2e-6 && drift < 2e-5 && values[offset] < 0.0f && values[offset + 1] > 0.0f &&
        std::abs(values[offset] - (*cpuFlux)[1].m_LeftFlux) < 1e-7 &&
        std::abs(values[offset + 1] - (*cpuFlux)[1].m_RightFlux) < 1e-7;
}

bool RunAMRGridResourceCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    using namespace Raven::ph::numerical;
    const std::array<AMRLevel1D, 3> input{{
        { 0, { 2, 4, 6, 8, 10, 12, 14, 16 } },
        { 1, { 4, 4, 6, 6, 8, 8, 10, 10 } },
        { 2, { 5.0 / 3.0, 7, 5, 7 } }
    }};
    auto grid = AMRHierarchy1D::Create(input, 1.0);
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto caps = device.QueryComputeCapabilities();
    if (grid.has_value() == false || encoder == nullptr || grid->Advance(0.0, 0.125).has_value() == false)
    {
        return false;
    }
    const std::array<AMRLevel1D, 1> overflow{{ { 0, { std::numeric_limits<double>::max() } } }};
    const auto large = AMRHierarchy1D::Create(overflow, 1.0);
    ComputeFailureEncoder failure;
    auto small = caps;
    small.MaxStorageBufferBytes = 48;
    if (large.has_value() == false || GPUAMRGridResources::Prepare(*large, failure, caps).has_value() ||
        GPUAMRGridResources::Prepare(*grid, failure, small).has_value() || failure.m_StorageAttempts != 0)
    {
        return false;
    }
    failure.m_FailAllocation = 2;
    if (GPUAMRGridResources::Prepare(*grid, failure, caps).has_value() ||
        failure.m_StorageAttempts != 2 || failure.m_FirstBuffer.expired() == false ||
        GPUAMRGridResources::Prepare(*grid, failure, caps).has_value() == false)
    {
        return false;
    }

    std::array<Ref<GPUParallelReduction>, 2> readers{};
    if (device.GetBackend() == RHIBackend::DirectX12)
    {
        RHIComputePipelineSpecification shader;
        if (LoadComputeTestShader(device.GetBackend(), "Reduction", "Reduction", shader) == false)
        {
            return false;
        }
        const auto resources = CreateRef<GPUComputeResources>(encoder, caps);
        for (auto& reader : readers)
        {
            reader = CreateRef<GPUParallelReduction>(resources, caps);
            if (reader->Prepare(shader, 1, GPUReductionType::Uint32, GPUReductionOperation::Max) == false)
            {
                return false;
            }
        }
    }

    const auto verify = [&](std::span<const std::uint32_t> metadata)
    {
        if (readers[0] != nullptr && (readers[0]->PrepareScratch() == false || readers[1]->PrepareScratch() == false))
        {
            return false;
        }
        std::vector<float> values;
        for (const auto& level : grid->GetLevels())
        {
            for (const double value : level.m_Values)
            {
                values.push_back(static_cast<float>(value));
            }
        }

        const auto before = encoder->GetStatistics();
        auto gpu = GPUAMRGridResources::Prepare(*grid, *encoder, caps);
        if (gpu.has_value() == false || gpu->GetTime() != grid->GetTime() ||
            gpu->GetLevelBytes() != metadata.size_bytes() || gpu->GetValueBytes() != values.size() * sizeof(float))
        {
            return false;
        }

        const auto tickets = CreateRef<std::array<Ref<RHIComputeReadback>, 2>>();
        const bool submitted = [&]()
        {
            const auto record = [snapshot = *gpu, tickets, readers](RHIComputeCommandEncoder& commands)
            {
                // DX12 はバッファを最初に使う Dispatch で初期転送を記録する。
                if ((readers[0] != nullptr && (readers[0]->Record(commands, snapshot.GetLevels()) == false ||
                     readers[1]->Record(commands, snapshot.GetValues()) == false)) ||
                    commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                (*tickets)[0] = commands.RequestBufferReadback(snapshot.GetLevels(), 0, snapshot.GetLevelBytes());
                (*tickets)[1] = commands.RequestBufferReadback(snapshot.GetValues(), 0, snapshot.GetValueBytes());
                return (*tickets)[0] != nullptr && (*tickets)[1] != nullptr;
            };
            return pFrame == nullptr ? record(*encoder) :
                encoder->QueueFrame(record) && pFrame->BeginFrame() == RHIFrameResult::Success &&
                pFrame->EndFrame() == RHIFrameResult::Success && pFrame->Present() != RHIFrameResult::FatalError;
        }();
        gpu.reset();
        if (submitted == false || (pFrame != nullptr && pFrame->Resize(320, 240) == false))
        {
            return false;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        const auto matches = [&](std::size_t index, std::span<const std::byte> expected)
        {
            std::vector<std::byte> bytes;
            auto status = (*tickets)[index]->Poll(bytes);
            while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                status = (*tickets)[index]->Poll(bytes);
            }
            return status == RHIComputeReadbackStatus::Ready && std::ranges::equal(bytes, expected);
        };
        const auto after = encoder->GetStatistics();
        const auto payload = metadata.size_bytes() + values.size() * sizeof(float);
        std::cout << pBackend << " amr_grid_resources upload_bytes=" << after.BufferBytes - before.BufferBytes
            << " readback_bytes=" << after.ReadbackBytes - before.ReadbackBytes << '\n';
        return matches(0, std::as_bytes(metadata)) && matches(1, std::as_bytes(std::span(values))) &&
            after.Buffers - before.Buffers == 2 && after.Readbacks - before.Readbacks == 2 &&
            after.BufferBytes - before.BufferBytes == payload && after.ReadbackBytes - before.ReadbackBytes == payload;
    };

    constexpr std::array<std::uint32_t, 12> before{ 0, 8, 0, 0, 1, 8, 8, 0, 2, 4, 16, 0 };
    constexpr std::array<std::uint32_t, 12> after{ 0, 8, 0, 0, 1, 8, 8, 0, 3, 6, 16, 0 };
    return Check(verify(before), "initial AMR upload") && grid->RegridFinest(3, 3) &&
        Check(verify(after), "AMR upload after regrid");
}

bool RunSparseGridResourceCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    using namespace Raven::ph::numerical;
    constexpr auto width = SparseTileGrid::TileWidth;
    constexpr std::array<GridIndex, 2> tiles{{ { 2, 1, 0 }, { 0, 0, 0 } }};
    auto grid = SparseTileGrid::Create({ 3 * width, 2 * width, width }, tiles);
    const auto encoder = device.CreateComputeCommandEncoder();
    const auto caps = device.QueryComputeCapabilities();
    if (grid.has_value() == false || encoder == nullptr)
    {
        return false;
    }

    constexpr GridIndex removedCell{ 2 * width + 1, width + 2, 3 };
    constexpr GridIndex retainedCell{ 0, 0, 0 };
    constexpr std::size_t removedSample = 1 + width * (2 + 3 * width);
    constexpr std::size_t bytesPerTile = 3 * sizeof(std::uint32_t) + SparseTileGrid::SamplesPerTile * sizeof(float);
    if (grid->Set(removedCell, std::numeric_limits<double>::max()) == false ||
        grid->Set(retainedCell, -1.0 / 3.0) == false)
    {
        return false;
    }
    ComputeFailureEncoder failureEncoder;
    auto smallCaps = caps;
    smallCaps.MaxStorageBufferBytes = bytesPerTile;
    if (GPUSparseGridResources::Prepare(*grid, failureEncoder, caps).has_value() ||
        grid->Set(removedCell, 1.0 / 7.0) == false ||
        GPUSparseGridResources::Prepare(*grid, failureEncoder, smallCaps).has_value() ||
        failureEncoder.m_StorageAttempts != 0)
    {
        return Check(false, "reject FP32 overflow and buffer capacity before allocation");
    }
    failureEncoder.m_FailAllocation = 2;
    if (GPUSparseGridResources::Prepare(*grid, failureEncoder, caps).has_value() ||
        failureEncoder.m_StorageAttempts != 2 || failureEncoder.m_FirstBuffer.expired() == false ||
        GPUSparseGridResources::Prepare(*grid, failureEncoder, caps).has_value() == false)
    {
        return Check(false, "release partial sparse upload and allow retry");
    }

    std::array<Ref<GPUParallelReduction>, 2> uploadReaders;
    if (device.GetBackend() == RHIBackend::DirectX12)
    {
        RHIComputePipelineSpecification shader;
        if (LoadComputeTestShader(device.GetBackend(), "Reduction", "Reduction", shader) == false)
        {
            return Check(false, "load DX12 initial upload reader");
        }
        const auto computeResources = CreateRef<GPUComputeResources>(encoder, caps);
        for (auto& reader : uploadReaders)
        {
            reader = CreateRef<GPUParallelReduction>(computeResources, caps);
            if (reader->Prepare(shader, 1, GPUReductionType::Uint32, GPUReductionOperation::Max) == false)
            {
                return false;
            }
        }
    }

    const auto verify = [&](std::span<const GridIndex> order, std::span<const double> nonzero)
    {
        if (uploadReaders[0] != nullptr &&
            (uploadReaders[0]->PrepareScratch() == false || uploadReaders[1]->PrepareScratch() == false))
        {
            return false;
        }
        const auto before = encoder->GetStatistics();
        auto resources = GPUSparseGridResources::Prepare(*grid, *encoder, caps);
        if (resources.has_value() == false || resources->GetTileCount() != order.size() ||
            resources->GetCoordinateBytes() != 3 * sizeof(std::uint32_t) * order.size() ||
            resources->GetValueBytes() != sizeof(float) * SparseTileGrid::SamplesPerTile * order.size())
        {
            return false;
        }

        struct Tickets
        {
            Ref<RHIComputeReadback> m_Coordinates;
            Ref<RHIComputeReadback> m_Values;
        };
        const auto tickets = CreateRef<Tickets>();
        const bool submitted = [&]()
        {
            const auto record = [resources, tickets, uploadReaders](RHIComputeCommandEncoder& commands)
            {
                // DX12 は初回の Dispatch で初期転送を記録する。入力だけを参照する縮約で両バッファを使用する。
                if (uploadReaders[0] != nullptr &&
                    (uploadReaders[0]->Record(commands, resources->GetCoordinates()) == false ||
                     uploadReaders[1]->Record(commands, resources->GetValues()) == false))
                {
                    return false;
                }
                if (commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                tickets->m_Coordinates = commands.RequestBufferReadback(resources->GetCoordinates(), 0, resources->GetCoordinateBytes());
                tickets->m_Values = commands.RequestBufferReadback(resources->GetValues(), 0, resources->GetValueBytes());
                return tickets->m_Coordinates != nullptr && tickets->m_Values != nullptr;
            };
            return pFrame == nullptr ? record(*encoder) :
                encoder->QueueFrame(record) && pFrame->BeginFrame() == RHIFrameResult::Success &&
                pFrame->EndFrame() == RHIFrameResult::Success && pFrame->Present() != RHIFrameResult::FatalError;
        }();
        // 呼び出し側の参照を破棄しても、記録とチケットが完了まで必要なデータを保持する。
        resources.reset();
        if (submitted == false || (pFrame != nullptr && pFrame->Resize(320, 240) == false))
        {
            return false;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        const auto matches = [deadline](const Ref<RHIComputeReadback>& ticket, std::span<const std::byte> expected)
        {
            if (ticket == nullptr)
            {
                return false;
            }
            std::vector<std::byte> bytes;
            auto status = ticket->Poll(bytes);
            while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                status = ticket->Poll(bytes);
            }
            return status == RHIComputeReadbackStatus::Ready && std::ranges::equal(bytes, expected);
        };
        std::vector<std::uint32_t> coordinates;
        std::vector<float> values(order.size() * SparseTileGrid::SamplesPerTile);
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            coordinates.insert(coordinates.end(), order[i].begin(), order[i].end());
            const auto local = order[i] == tiles[0] ? removedSample : 0;
            values[i * SparseTileGrid::SamplesPerTile + local] = static_cast<float>(nonzero[i]);
        }
        const auto after = encoder->GetStatistics();
        const auto payloadBytes = order.size() * bytesPerTile;
        std::cout << pBackend << " sparse_grid_resources active=" << order.size()
            << " upload_bytes=" << after.BufferBytes - before.BufferBytes
            << " readback_bytes=" << after.ReadbackBytes - before.ReadbackBytes << '\n';
        return matches(tickets->m_Coordinates, std::as_bytes(std::span(coordinates))) &&
            matches(tickets->m_Values, std::as_bytes(std::span(values))) &&
            after.Buffers - before.Buffers == 2 && after.BufferBytes - before.BufferBytes == payloadBytes &&
            after.Readbacks - before.Readbacks == 2 && after.ReadbackBytes - before.ReadbackBytes == payloadBytes;
    };

    constexpr std::array initialValues{ 1.0 / 7.0, -1.0 / 3.0 };
    constexpr std::array<GridIndex, 1> remainingTiles{ tiles[1] };
    constexpr std::array remainingValues{ -1.0 / 3.0 };
    constexpr std::array reorderedTiles{ tiles[1], tiles[0] };
    constexpr std::array reorderedValues{ -1.0 / 3.0, 0.0 };
    return Check(verify(tiles, initialValues), "initial sparse upload") &&
        grid->RemoveTile(tiles[0]) && Check(verify(remainingTiles, remainingValues), "sparse upload after removal") &&
        grid->AddTile(tiles[0]) && Check(verify(reorderedTiles, reorderedValues), "sparse upload after slot reuse");
}

bool RunGridPoissonCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    const bool passed = RunGridPoissonCase(device, pBackend, pFrame, false) &&
        RunGridPoissonCase(device, pBackend, pFrame, true);
    std::cout << (passed ? "[PASS] " : "[FAIL] ") << pBackend << " GPU Grid Poisson\n";
    return passed;
}
