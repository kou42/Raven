#include "Raven/Renderer/Compute/GPUStochasticEnsemble.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "StochasticTestSupport.h"
#include <bit>
#include <chrono>
#include <cstring>
#include <thread>

bool LoadComputeTestShader(Raven::RHIBackend backend, const std::string& sourceName, const std::string& binaryName,
                           Raven::RHIComputePipelineSpecification& shader);

namespace
{
namespace R = Raven;
namespace Math = Raven::math;
namespace S = Raven::math::stochastic;
using Clock = std::chrono::steady_clock;

bool Submit(R::RHIComputeCommandEncoder& encoder, R::RHISceneFrameLifecycle* pFrame,
            const R::RHIComputeCommandEncoder::FrameRecorder& work)
{
    return pFrame == nullptr ? work(encoder)
                             : encoder.QueueFrame(work) && pFrame->BeginFrame() == R::RHIFrameResult::Success &&
                                   pFrame->EndFrame() == R::RHIFrameResult::Success &&
                                   pFrame->Present() != R::RHIFrameResult::FatalError && pFrame->Resize(320, 240);
}

struct Sample
{
    std::vector<std::uint32_t> m_Words;
    double m_GpuUs = 0;
    double m_CpuUs = 0;
    double m_ElapsedUs = 0;
    std::size_t m_UploadBytes = 0;
};

class FailureEncoder final : public R::RHIComputeCommandEncoder
{
public:
    R::Ref<R::RHIComputePipeline> CreatePipeline(const R::RHIComputePipelineSpecification&) override
    {
        return R::CreateRef<R::RHIComputePipeline>();
    }
    R::Ref<R::RHIComputeResource> CreateStorageBuffer(std::size_t, const void*) override
    {
        ++m_AllocationAttempts;
        if (m_AllocationAttempts == m_FailAllocation)
        {
            return nullptr;
        }
        return R::CreateRef<R::RHIComputeResource>();
    }
    R::Ref<R::RHIComputeResource> CreateStorageImage3D(const R::RHIComputeExtent&) override
    {
        return nullptr;
    }
    bool Dispatch(const R::Ref<R::RHIComputePipeline>&, std::span<const R::RHIComputeBinding>,
                  const R::RHIComputeExtent&) override
    {
        return true;
    }
    bool Barrier(R::RHIComputeConsumer) override
    {
        return false;
    }
    R::Ref<R::RHIComputeReadback> RequestBufferReadback(const R::Ref<R::RHIComputeResource>&, std::size_t,
                                                        std::size_t) override
    {
        return nullptr;
    }
    bool CanPrepareResources() const override
    {
        return true;
    }
    std::size_t m_AllocationAttempts = 0;
    std::size_t m_FailAllocation = 2;
};

bool Execute(R::RHIComputeCommandEncoder& encoder, R::RHISceneFrameLifecycle* pFrame,
             const R::Ref<R::GPUComputeResources>& resources, const R::RHIComputeCapabilities& caps,
             const R::RHIComputePipelineSpecification& shader, const R::GPUStochasticConfig& config, bool isReadback,
             Sample& sample)
{
    const auto start = Clock::now();
    auto plan = R::CreateRef<R::GPUStochasticEnsemble>(resources, caps);
    if (plan->Prepare(shader, config) == false || plan->GetResult() != nullptr)
    {
        return false;
    }
    sample.m_UploadBytes = plan->GetUploadBytes();
    auto timestamp = R::CreateRef<R::Ref<R::RHIComputeTimestamp>>();
    auto ticket = R::CreateRef<R::Ref<R::RHIComputeReadback>>();
    auto cpu = R::CreateRef<double>(0);
    const auto record = [plan, timestamp, ticket, cpu, isReadback, config](R::RHIComputeCommandEncoder& commands)
    {
        if (commands.MeasureGpuWork(
                [&](R::RHIComputeCommandEncoder& measured)
                {
                    const auto before = Clock::now();
                    const bool recorded = plan->Record(measured);
                    *cpu = std::chrono::duration<double, std::micro>(Clock::now() - before).count();
                    return recorded;
                },
                *timestamp) == false)
        {
            return false;
        }
        if (isReadback)
        {
            if (commands.Barrier(R::RHIComputeConsumer::BufferReadback) == false)
            {
                return false;
            }
            *ticket = commands.RequestBufferReadback(plan->GetResult(), 0, config.m_PathCount * sizeof(std::uint32_t));
            return *ticket != nullptr;
        }
        return true;
    };
    if (Submit(encoder, pFrame, record) == false || *timestamp == nullptr)
    {
        return false;
    }
    const auto deadline = Clock::now() + std::chrono::seconds(15);
    double nanoseconds = 0;
    auto status = (*timestamp)->Poll(nanoseconds);
    while (status == R::RHIComputeReadbackStatus::Pending && Clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = (*timestamp)->Poll(nanoseconds);
    }
    if (status != R::RHIComputeReadbackStatus::Ready)
    {
        return false;
    }
    if (isReadback)
    {
        std::vector<std::byte> bytes;
        status = (*ticket)->Poll(bytes);
        while (status == R::RHIComputeReadbackStatus::Pending && Clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = (*ticket)->Poll(bytes);
        }
        if (status != R::RHIComputeReadbackStatus::Ready || bytes.size() != config.m_PathCount * sizeof(std::uint32_t))
        {
            return false;
        }
        sample.m_Words.resize(config.m_PathCount);
        std::memcpy(sample.m_Words.data(), bytes.data(), bytes.size());
    }
    sample.m_GpuUs = nanoseconds / 1000;
    sample.m_CpuUs = *cpu;
    sample.m_ElapsedUs = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    return true;
}
} // namespace
bool RunStochasticCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    namespace R = Raven;
    namespace T = StochasticTests;
    T::TestContext test;
    R::RHIComputePipelineSpecification shader;
    const auto encoder = device.CreateComputeCommandEncoder();
    if (encoder == nullptr ||
        LoadComputeTestShader(device.GetBackend(), "StochasticOU", "StochasticOU", shader) == false)
    {
        return false;
    }
    auto caps = device.QueryComputeCapabilities();
    auto resources = R::CreateRef<R::GPUComputeResources>(encoder, caps);
    R::GPUStochasticConfig config;
    config.m_Stream = 681;
    config.m_Output = R::GPUStochasticOutput::CounterWords;
    config.m_PathCount = 4096;
    Sample sample;
    if (Execute(*encoder, pFrame, resources, caps, shader, config, true, sample) == false)
    {
        return false;
    }
    for (std::uint32_t i = 0; i < config.m_PathCount; ++i)
    {
        test.Check(sample.m_Words[i] == R::GPUStochasticEnsemble::CounterWord(i, config.m_Stream), "counter bits");
    }
    config.m_Output = R::GPUStochasticOutput::FixedNormal;
    for (auto count : {1u, 127u, 128u, 129u})
    {
        config.m_PathCount = count;
        if (Execute(*encoder, pFrame, resources, caps, shader, config, true, sample) == false)
        {
            return false;
        }
        const float expected = R::GPUStochasticEnsemble::ReferenceTerminal(config, 0);
        for (auto word : sample.m_Words)
        {
            test.Check(std::abs(std::bit_cast<float>(word) - expected) <= 2e-5, "fixed Z");
        }
    }
    config.m_Output = R::GPUStochasticOutput::Terminal;
    config.m_Stream = 682;
    // EI705: 同一seedと構成で毎回独立にprepare/submit/readback/破棄し、
    // 同一backendにおける再初期化と資源寿命の結果を比較する。
    {
        auto repeatConfig = config;
        repeatConfig.m_PathCount = 129;
        Sample previous;
        if (Execute(*encoder, pFrame, resources, caps, shader, repeatConfig, true, previous) == false)
        {
            return false;
        }
        for (int run = 1; run < 3; ++run)
        {
            Sample current;
            if (Execute(*encoder, pFrame, resources, caps, shader, repeatConfig, true, current) == false)
            {
                return false;
            }
            test.Check(current.m_Words == previous.m_Words, "EI705 independent prepare/readback repeat");
        }
    }
    config.m_PathCount = 65536;
    if (Execute(*encoder, pFrame, resources, caps, shader, config, true, sample) == false)
    {
        return false;
    }
    Math::RunningStatistics<double> stats;
    double squared = 0;
    double maxError = 0;
    for (std::uint32_t i = 0; i < config.m_PathCount; ++i)
    {
        const float actual = std::bit_cast<float>(sample.m_Words[i]);
        stats.Add(actual);
        const double error = std::abs(actual - R::GPUStochasticEnsemble::ReferenceTerminal(config, i));
        squared += error * error;
        maxError = std::max(maxError, error);
    }
    const double mean = 1 - std::exp(-2.);
    const double variance = .0625 * (1 - std::exp(-4.));
    T::CheckNormal(test, stats, mean, variance, "GPU OU");
    Math::Pcg32 referenceEngine(20261222, 682);
    Math::RunningStatistics<double> cpuDistribution;
    for (std::uint32_t path = 0; path < config.m_PathCount; ++path)
    {
        double value = 0;
        for (int step = 0; step < 64; ++step)
        {
            const auto next =
                S::SampleOrnsteinUhlenbeckExact(referenceEngine, config.m_Process, value, config.m_DeltaTime);
            test.Check(next.m_Status == S::StochasticStatus::Success, "CPU OU");
            value = next.m_Value;
        }
        cpuDistribution.Add(value);
    }
    T::CheckNormal(test, cpuDistribution, mean, variance, "CPU independent OU");
    const double rms = std::sqrt(squared / config.m_PathCount);
    std::cout << pBackend << " GPU OU RMS=" << rms << " max=" << maxError << '\n';
    test.Check(rms <= 1e-4 && maxError <= .002, "FP32 reference");
    config.m_PathCount = 1u << 20;
    config.m_Stream = 683;
    if (Execute(*encoder, pFrame, resources, caps, shader, config, true, sample) == false)
    {
        return false;
    }
    auto limited = caps;
    limited.MaxGroups[0] = std::min(1024u, caps.MaxGroups[0]);
    Sample split;
    if (Execute(*encoder, pFrame, resources, limited, shader, config, true, split) == false)
    {
        return false;
    }
    test.Check(sample.m_Words == split.m_Words, "dispatch partition invariance");
    Math::RunningStatistics<double> large;
    T::PairedStatistics adjacent;
    for (std::size_t i = 0; i < sample.m_Words.size(); ++i)
    {
        const double x = std::bit_cast<float>(sample.m_Words[i]);
        large.Add(x);
        if (i > 0)
        {
            adjacent.Add(x, std::bit_cast<float>(sample.m_Words[i - 1]));
        }
    }
    T::CheckNormal(test, large, mean, variance, "GPU large OU");
    adjacent.Check(test, 0, variance, variance, "GPU neighboring paths");
    config.m_DeltaTime = 0;
    config.m_Initial = 2;
    config.m_PathCount = 129;
    config.m_Stream = 684;
    if (Execute(*encoder, pFrame, resources, caps, shader, config, true, sample) == false)
    {
        return false;
    }
    for (auto word : sample.m_Words)
    {
        test.Check(std::bit_cast<float>(word) == 2, "zero step");
    }
    config.m_DeltaTime = 1. / 64;
    config.m_Process.m_Sigma = 0;
    if (Execute(*encoder, pFrame, resources, caps, shader, config, true, sample) == false)
    {
        return false;
    }
    for (auto word : sample.m_Words)
    {
        test.Check(std::abs(std::bit_cast<float>(word) - static_cast<float>(1 + std::exp(-2.))) <= 2e-5, "zero noise");
    }
    R::GPUStochasticEnsemble invalid(resources, caps);
    config.m_PathCount = 0;
    test.Check(invalid.Prepare(shader, config) == false && invalid.GetResult() == nullptr, "invalid count");
    auto failureEncoder = R::CreateRef<FailureEncoder>();
    auto failureResources = R::CreateRef<R::GPUComputeResources>(failureEncoder, caps);
    R::GPUStochasticEnsemble transaction(failureResources, caps);
    config.m_PathCount = 129;
    test.Check(transaction.Prepare(shader, config) == false && transaction.GetResult() == nullptr, "allocation failure");
    failureEncoder->m_FailAllocation = 0;
    test.Check(transaction.Prepare(shader, config) && transaction.Record(*failureEncoder) == false &&
        transaction.GetResult() == nullptr && transaction.Record(*failureEncoder) == false, "partial record unpublished");
    config = {};
    for (const auto count : {65536u, 1048576u})
    {
        config.m_PathCount = count;
        const auto cpuStart = Clock::now();
        double checksum = 0;
        for (std::uint32_t path = 0; path < count; ++path)
        {
            checksum += R::GPUStochasticEnsemble::ReferenceTerminal(config, path);
        }
        std::cout << "STA08 CPU FP32 paths=" << count
                  << " elapsed_us=" << std::chrono::duration<double, std::micro>(Clock::now() - cpuStart).count()
                  << " checksum=" << checksum << '\n';
        for (const bool readback : {false, true})
        {
            std::vector<double> gpu, cpu, elapsed;
            R::RHIComputeStatistics initial{};
            std::size_t upload = 0;
            for (int i = 0; i < 35; ++i)
            {
                if (i == 5)
                {
                    initial = encoder->GetStatistics();
                }
                if (Execute(*encoder, pFrame, resources, caps, shader, config, readback, sample) == false)
                {
                    return false;
                }
                if (i >= 5)
                {
                    gpu.push_back(sample.m_GpuUs);
                    cpu.push_back(sample.m_CpuUs);
                    elapsed.push_back(sample.m_ElapsedUs);
                    upload += sample.m_UploadBytes;
                }
            }
            std::sort(gpu.begin(), gpu.end());
            std::sort(cpu.begin(), cpu.end());
            std::sort(elapsed.begin(), elapsed.end());
            const auto end = encoder->GetStatistics();
            std::cout << "STA08 " << pBackend << " paths=" << count << " readback=" << readback << " GPU_us=" << gpu[15]
                      << " p95=" << gpu[28] << " CPU_us=" << cpu[15] << " complete_us=" << elapsed[15]
                      << " upload=" << upload << " readback_bytes=" << end.ReadbackBytes - initial.ReadbackBytes
                      << " dispatch=" << end.Dispatches - initial.Dispatches
                      << " barriers=" << end.BarrierCalls - initial.BarrierCalls << '\n';
        }
    }
    if (test.Finish("GPUStochasticIntegrationTests") != 0)
    {
        return false;
    }
    std::cout << "[PASS] GPU Stochastic OU " << pBackend << '\n';
    return true;
}
