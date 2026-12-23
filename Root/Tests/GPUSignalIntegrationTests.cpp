#include "Raven/Renderer/Compute/GPUFFTConvolution.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Math/Signal/FftPlan.h"
#include "AdvancedSignalTestSupport.h"
#include <chrono>
#include <cstring>
#include <thread>
bool LoadComputeTestShader(Raven::RHIBackend backend, const std::string& sourceName, const std::string& binaryName,
                           Raven::RHIComputePipelineSpecification& shader);
namespace
{
namespace R = Raven;
namespace M = Raven::math;
using Clock = std::chrono::steady_clock;
class SignalFailureEncoder final : public R::RHIComputeCommandEncoder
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
        ++m_DispatchAttempts;
        return m_DispatchAttempts != m_FailDispatch;
    }
    bool Barrier(R::RHIComputeConsumer) override
    {
        return true;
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
    std::size_t m_DispatchAttempts = 0;
    std::size_t m_FailDispatch = 2;
};

bool Submit(R::RHIComputeCommandEncoder& encoder, R::RHISceneFrameLifecycle* pFrame,
            const R::RHIComputeCommandEncoder::FrameRecorder& work)
{
    return pFrame == nullptr ? work(encoder)
                             : encoder.QueueFrame(work) && pFrame->BeginFrame() == R::RHIFrameResult::Success &&
                                   pFrame->EndFrame() == R::RHIFrameResult::Success &&
                                   pFrame->Present() != R::RHIFrameResult::FatalError && pFrame->Resize(320, 240);
}
bool Read(const R::Ref<R::RHIComputeReadback>& ticket, std::vector<float>& values)
{
    if (ticket == nullptr)
    {
        return false;
    }
    std::vector<std::byte> bytes;
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    auto status = ticket->Poll(bytes);
    while (status == R::RHIComputeReadbackStatus::Pending && Clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = ticket->Poll(bytes);
    }
    if (status != R::RHIComputeReadbackStatus::Ready || bytes.size() != values.size() * sizeof(float))
    {
        return false;
    }
    std::memcpy(values.data(), bytes.data(), bytes.size());
    return true;
}
bool Capture(R::RHIComputeCommandEncoder& encoder, R::RHISceneFrameLifecycle* frame,
             const R::Ref<R::RHIComputeResource>& data, std::size_t bytes,
             const R::RHIComputeCommandEncoder::FrameRecorder& operation, std::vector<float>& result)
{
    auto ticket = R::CreateRef<R::Ref<R::RHIComputeReadback>>();
    if (!Submit(encoder, frame,
                [=](auto& commands)
                {
                    if (!operation(commands) || !commands.Barrier(R::RHIComputeConsumer::BufferReadback))
                    {
                        return false;
                    }
                    *ticket = commands.RequestBufferReadback(data, 0, bytes);
                    return *ticket != nullptr;
                }))
    {
        return false;
    }
    return Read(*ticket, result);
}
} // namespace
bool RunSignalCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    namespace T = SignalTests;
    T::Test test;
    R::RHIComputePipelineSpecification fft, multiply;
    auto encoder = device.CreateComputeCommandEncoder();
    if (encoder == nullptr || !LoadComputeTestShader(device.GetBackend(), "FourierFft", "FourierFft", fft) ||
        !LoadComputeTestShader(device.GetBackend(), "FourierMultiply", "FourierMultiply", multiply))
    {
        return false;
    }
    const auto caps = device.QueryComputeCapabilities();
    auto resources = R::CreateRef<R::GPUComputeResources>(encoder, caps);
    // EI804: test-only encoder で allocation と途中 dispatch の失敗を再現する。
    // 実GPUに不完全なcommandを送らず、公開結果と再準備の契約を確認する。
    {
        auto failureEncoder = R::CreateRef<SignalFailureEncoder>();
        auto failureResources = R::CreateRef<R::GPUComputeResources>(failureEncoder, caps);
        const std::vector<float> input(32, .25f);
        const std::vector<float> kernel(32, .5f);
        R::GPUFFTConvolution failed;
        test.Check(failed.Prepare(failureResources, caps, fft, multiply, 16, 1, input, kernel) == false &&
            failed.GetResult() == nullptr, "EI804 allocation failure");
        failureEncoder->m_FailAllocation = 0;
        test.Check(failed.Prepare(failureResources, caps, fft, multiply, 16, 1, input, kernel),
            "EI804 prepare again after failed allocation");
        test.Check(failed.Record(*failureEncoder) == false && failed.GetResult() == nullptr,
            "EI804 partial dispatch failure hides result");
        test.Check(failed.Record(*failureEncoder) == false, "EI804 partial command cannot be retried");
        failureEncoder->m_FailDispatch = 0;
        R::GPUFFTConvolution recovered;
        test.Check(recovered.Prepare(failureResources, caps, fft, multiply, 16, 1, input, kernel) &&
            recovered.Record(*failureEncoder) && recovered.GetResult() != nullptr,
            "EI804 fresh plan after failure");
    }
    for (std::uint32_t length : {1u, 2u, 64u, 128u, 256u})
    {
        for (std::uint32_t batches : {1u, 7u, 129u, 4096u})
        {
            std::vector<float> values(length * batches * 2);
            M::Pcg32 rng(20261224, 862);
            for (auto& value : values)
            {
                value = 2 * M::Random01<float>(rng) - 1;
            }
            auto data = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
            auto forward = R::CreateRef<R::GPUFourierTransform>();
            auto inverse = R::CreateRef<R::GPUFourierTransform>();
            auto limited = caps;
            if (batches == 129)
            {
                limited.MaxGroups[0] = std::min(7u, caps.MaxGroups[0]);
            }
            if (data == nullptr || !forward->Prepare(resources, limited, fft, length, batches, false) ||
                !inverse->Prepare(resources, caps, fft, length, batches, true))
            {
                return false;
            }
            std::vector<float> actual(values.size());
            if (!Capture(
                    *encoder, pFrame, data, values.size() * sizeof(float),
                    [=](auto& commands) { return forward->Record(commands, data); }, actual))
            {
                return false;
            }
            // EI803: 同じ入力を通常dispatchでも実行し、分割境界でのbatch干渉を直接比較する。
            if (length == 256 && batches == 129)
            {
                auto ordinaryData = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
                auto ordinary = R::CreateRef<R::GPUFourierTransform>();
                std::vector<float> reference(values.size());
                if (ordinaryData == nullptr || ordinary->Prepare(resources, caps, fft, length, batches, false) == false ||
                    Capture(*encoder, pFrame, ordinaryData, values.size() * sizeof(float),
                        [=](auto& commands) { return ordinary->Record(commands, ordinaryData); }, reference) == false)
                {
                    return false;
                }
                double difference = 0;
                double referencePower = 0;
                for (std::size_t i = 0; i < reference.size(); ++i)
                {
                    const double error = static_cast<double>(actual[i]) - reference[i];
                    difference += error * error;
                    referencePower += static_cast<double>(reference[i]) * reference[i];
                }
                const double relativeDifference = std::sqrt(difference / std::max(referencePower, 1e-20));
                const bool isBitwiseEqual = std::memcmp(actual.data(), reference.data(), actual.size() * sizeof(float)) == 0;
                test.Check(relativeDifference <= 5e-5, "EI803 split/ordinary FFT");
                std::cout << "EI803 " << pBackend << " relative=" << relativeDifference
                          << " bitwise=" << isBitwiseEqual << '\n';
            }
            const auto plan = M::FftPlan<float>::Create(length);
            std::vector<std::complex<float>> line(length), scratch(plan->GetScratchSize());
            double squared = 0, power = 0;
            for (std::uint32_t b = 0; b < batches; ++b)
            {
                for (std::uint32_t i = 0; i < length; ++i)
                {
                    line[i] = {values[(b * length + i) * 2], values[(b * length + i) * 2 + 1]};
                }
                if (!plan->Execute(line, scratch))
                {
                    return false;
                }
                for (std::uint32_t i = 0; i < length; ++i)
                {
                    const std::complex<float> observed(actual[(b * length + i) * 2], actual[(b * length + i) * 2 + 1]);
                    squared += std::norm(observed - line[i]);
                    power += std::norm(line[i]);
                }
            }
            const double relative = std::sqrt(squared / std::max(power, 1e-20));
            test.Check(relative <= 5e-5, "GPU FFT response");
            if (!Capture(
                    *encoder, pFrame, data, values.size() * sizeof(float),
                    [=](auto& commands) { return inverse->Record(commands, data); }, actual))
            {
                return false;
            }
            double rms = 0;
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                rms += std::pow(actual[i] - values[i], 2);
            }
            rms = std::sqrt(rms / values.size());
            test.Check(rms <= 5e-5, "GPU FFT inverse");
            if (batches == 4096)
            {
                std::cout << "SGA07 " << pBackend << " FFT N=" << length << " batches=" << batches
                          << " relative=" << relative << " inverse=" << rms << '\n';
            }
        }
    }
    {
        constexpr std::uint32_t length = 256, batches = 4096;
        std::vector<float> input(length * batches * 2), kernel(length * 2), actual(input.size());
        M::Pcg32 rng(20261224, 863);
        for (std::uint32_t b = 0; b < batches; ++b)
        {
            for (std::uint32_t i = 0; i < 128; ++i)
            {
                input[(b * length + i) * 2] = 2 * M::Random01<float>(rng) - 1;
            }
        }
        for (std::uint32_t i = 0; i < 129; ++i)
        {
            kernel[2 * i] = (2 * M::Random01<float>(rng) - 1) / 129;
        }
        auto convolution = R::CreateRef<R::GPUFFTConvolution>();
        if (!convolution->Prepare(resources, caps, fft, multiply, length, batches, input, kernel))
        {
            return false;
        }
        auto ticket = R::CreateRef<R::Ref<R::RHIComputeReadback>>();
        if (!Submit(*encoder, pFrame,
                    [=](auto& commands)
                    {
                        if (!convolution->Record(commands) || !commands.Barrier(R::RHIComputeConsumer::BufferReadback))
                        {
                            return false;
                        }
                        *ticket =
                            commands.RequestBufferReadback(convolution->GetResult(), 0, input.size() * sizeof(float));
                        return *ticket != nullptr;
                    }) ||
            !Read(*ticket, actual))
        {
            return false;
        }
        double squared = 0, power = 0, maxError = 0;
        for (std::uint32_t b = 0; b < batches; ++b)
        {
            for (std::uint32_t i = 0; i < length; ++i)
            {
                double expected = 0;
                for (std::uint32_t k = 0; k < 129; ++k)
                {
                    if (i >= k && i - k < 128)
                    {
                        expected += static_cast<double>(kernel[2 * k]) * input[(b * length + i - k) * 2];
                    }
                }
                const double error = actual[(b * length + i) * 2] - expected;
                squared += error * error + std::pow(actual[(b * length + i) * 2 + 1], 2);
                power += expected * expected;
                maxError = std::max(maxError, std::abs(error));
            }
        }
        const double relative = std::sqrt(squared / power);
        std::cout << "SGA07 " << pBackend << " convolution relative=" << relative << " max=" << maxError << '\n';
        test.Check(relative <= 1e-4 && maxError <= .005, "GPU convolution");
    }
    for (std::uint32_t batches : {256u, 4096u, 65536u})
    {
        constexpr std::uint32_t length = 256;
        std::vector<float> values(static_cast<std::size_t>(length) * batches * 2, .01f);
        const auto data = encoder->CreateStorageBuffer(values.size() * sizeof(float), values.data());
        auto forward = R::CreateRef<R::GPUFourierTransform>();
        auto inverse = R::CreateRef<R::GPUFourierTransform>();
        if (data == nullptr || !forward->Prepare(resources, caps, fft, length, batches, false) ||
            !inverse->Prepare(resources, caps, fft, length, batches, true))
        {
            return false;
        }
        for (bool readback : {false, true})
        {
            std::vector<double> samples, wall, cpu;
            auto initial = encoder->GetStatistics();
            for (int run = 0; run < 35; ++run)
            {
                if (run == 5)
                {
                    initial = encoder->GetStatistics();
                }
                auto timestamp = R::CreateRef<R::Ref<R::RHIComputeTimestamp>>();
                auto ticket = R::CreateRef<R::Ref<R::RHIComputeReadback>>();
                auto recording = R::CreateRef<double>(0);
                const auto start = Clock::now();
                const auto work = [=](auto& commands)
                {
                    const auto before = Clock::now();
                    const bool ok = forward->Record(commands, data) && inverse->Record(commands, data);
                    *recording = std::chrono::duration<double, std::micro>(Clock::now() - before).count();
                    return ok;
                };
                const auto byteCount = values.size() * sizeof(float);
                const auto record = [=](auto& commands)
                {
                    if (!commands.MeasureGpuWork(work, *timestamp))
                    {
                        return false;
                    }
                    if (readback)
                    {
                        if (!commands.Barrier(R::RHIComputeConsumer::BufferReadback))
                        {
                            return false;
                        }
                        *ticket = commands.RequestBufferReadback(data, 0, byteCount);
                        return *ticket != nullptr;
                    }
                    return true;
                };
                if (!Submit(*encoder, pFrame, record) || *timestamp == nullptr)
                {
                    return false;
                }
                double ns = 0;
                auto status = (*timestamp)->Poll(ns);
                const auto deadline = Clock::now() + std::chrono::seconds(30);
                while (status == R::RHIComputeReadbackStatus::Pending && Clock::now() < deadline)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    status = (*timestamp)->Poll(ns);
                }
                if (status != R::RHIComputeReadbackStatus::Ready)
                {
                    return false;
                }
                if (readback && !Read(*ticket, values))
                {
                    return false;
                }
                if (run >= 5)
                {
                    samples.push_back(ns / 1000);
                    cpu.push_back(*recording);
                    wall.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
                }
            }
            std::sort(samples.begin(), samples.end());
            std::sort(cpu.begin(), cpu.end());
            std::sort(wall.begin(), wall.end());
            const auto end = encoder->GetStatistics();
            std::cout << "SGA07 " << pBackend << " batches=" << batches << " readback=" << readback
                      << " pair_gpu_us=" << samples[15] << " p95=" << samples[28] << " cpu_us=" << cpu[15]
                      << " complete_us=" << wall[15] << " bytes=" << values.size() * sizeof(float)
                      << " readback_bytes=" << end.ReadbackBytes - initial.ReadbackBytes
                      << " dispatches=" << end.Dispatches - initial.Dispatches
                      << " barriers=" << end.BarrierCalls - initial.BarrierCalls << '\n';
        }
    }
    if (test.Finish("GPUSignalIntegrationTests") != 0)
    {
        return false;
    }
    std::cout << "[PASS] GPU Advanced Signal " << pBackend << '\n';
    return true;
}
