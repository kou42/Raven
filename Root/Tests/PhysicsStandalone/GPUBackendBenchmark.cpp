#include "GPUBackendBenchmark.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <thread>
#include <vector>

namespace Physics = Raven::ph;
using Execution = Physics::SPHExecution;
using Mode = Physics::PhysicsExecutionMode;
using Clock = std::chrono::steady_clock;
using Status = Raven::RHIComputeReadbackStatus;

namespace
{
constexpr int Repeats = 5;
constexpr std::uint32_t Steps = 20;
constexpr float Step = 0.001f;
constexpr std::chrono::seconds Timeout{60};

double GetMilliseconds(Clock::time_point begin, Clock::time_point end)
{
    return std::chrono::duration<double, std::milli>(end - begin).count();
}

double GetMedian(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

// 1辺がedge個の粒子の塊。間隔と質量は、比較テストの125個の塊と同じにする。
std::vector<Physics::FluidParticle> MakeBlock(int edge)
{
    std::vector<Physics::FluidParticle> particles;
    for (int z = 0; z < edge; ++z)
    {
        for (int y = 0; y < edge; ++y)
        {
            for (int x = 0; x < edge; ++x)
            {
                Physics::FluidParticle particle;
                particle.Position = {0.05f * static_cast<float>(x), 0.05f * static_cast<float>(y), 0.05f * static_cast<float>(z)};
                particle.Mass = 0.125f;
                particles.push_back(particle);
            }
        }
    }
    return particles;
}

template <typename Ticket>
void WaitUntilReady(Ticket&& poll)
{
    const auto deadline = Clock::now() + Timeout;
    auto status = poll();
    while (status == Status::Pending && Clock::now() < deadline)
    {
        // 短い処理の時間を測るため、眠らずに確認を続ける。
        std::this_thread::yield();
        status = poll();
    }
    Check(status == Status::Ready, "benchmark wait");
}

struct GpuTimes
{
    std::vector<double> m_Prepare;
    std::vector<double> m_Record;
    std::vector<double> m_Wait;
    std::vector<double> m_Readback;
    std::vector<double> m_Total;
};

// stepsPerSubmitが0なら、Contextの規則だけで送る。
GpuTimes MeasureGpu(const GPUBackend& backend, const std::function<void()>& submit,
    const std::vector<Physics::FluidParticle>& particles, Execution::Requirements requirements,
    std::uint32_t stepsPerSubmit, Execution& execution)
{
    const auto& encoder = backend.m_SphDevice.m_Encoder;
    GpuTimes times;
    // 最初の1回は、Driverの準備を含むため捨てる。
    for (int repeat = -1; repeat < Repeats; ++repeat)
    {
        const auto begin = Clock::now();
        Check(execution.Initialize(particles, {}, Step, Mode::GPU, &backend.m_SphDevice, requirements), "benchmark prepare");
        const auto prepared = Clock::now();
        if (stepsPerSubmit == 0)
        {
            Check(execution.AdvanceResident(Steps), "benchmark record");
        }
        else
        {
            for (std::uint32_t step = 0; step < Steps; step += stepsPerSubmit)
            {
                Check(execution.AdvanceResident(std::min(stepsPerSubmit, Steps - step)), "benchmark record");
                submit();
            }
        }
        const auto completion = encoder->TrackCompletion();
        Check(completion != nullptr, "benchmark completion");
        submit();
        const auto recorded = Clock::now();
        WaitUntilReady([&]() { return completion->Poll(); });
        const auto completed = Clock::now();
        Check(execution.Checkpoint(Timeout), "benchmark readback");
        const auto finished = Clock::now();
        if (repeat >= 0)
        {
            times.m_Prepare.push_back(GetMilliseconds(begin, prepared));
            times.m_Record.push_back(GetMilliseconds(prepared, recorded));
            times.m_Wait.push_back(GetMilliseconds(recorded, completed));
            times.m_Readback.push_back(GetMilliseconds(completed, finished));
            times.m_Total.push_back(GetMilliseconds(prepared, finished));
        }
    }
    return times;
}

double MeasureCpu(const std::vector<Physics::FluidParticle>& particles, Execution::Requirements requirements, Execution& execution)
{
    std::vector<double> times;
    for (int repeat = 0; repeat < Repeats; ++repeat)
    {
        Check(execution.Initialize(particles, {}, Step, Mode::CPU, nullptr, requirements), "benchmark CPU prepare");
        const auto begin = Clock::now();
        Check(execution.Advance(Steps), "benchmark CPU");
        times.push_back(GetMilliseconds(begin, Clock::now()));
    }
    return GetMedian(times);
}

float GetPositionError(const Execution& left, const Execution& right)
{
    float error = 0.0f;
    for (std::size_t index = 0; index < left.GetConfirmedParticles().size(); ++index)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            error = std::max(error, std::abs(left.GetConfirmedParticles()[index].Position[axis] -
                right.GetConfirmedParticles()[index].Position[axis]));
        }
    }
    return error;
}

void MeasureSph(const GPUBackend& backend, const std::function<void()>& submit)
{
    std::printf("sph,timing,particles,steps,cpu_ms,gpu_total_ms,prepare_ms,record_ms,wait_ms,readback_ms,position_error_m\n");
    for (const auto timing : {Execution::Timing::Fixed, Execution::Timing::Adaptive})
    {
        const bool isAdaptive = timing == Execution::Timing::Adaptive;
        if (isAdaptive && backend.m_Capabilities.SupportsShaderFloat64 == false)
        {
            std::printf("sph,adaptive,unsupported\n");
            continue;
        }
        for (const int edge : {5, 16, 32})
        {
            const auto particles = MakeBlock(edge);
            Execution cpu;
            Execution gpu;
            const double cpuTime = MeasureCpu(particles, {timing, false}, cpu);
            const auto times = MeasureGpu(backend, submit, particles, {timing, false}, 0, gpu);
            std::printf("sph,%s,%zu,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3g\n", isAdaptive ? "adaptive" : "fixed",
                particles.size(), Steps, cpuTime, GetMedian(times.m_Total), GetMedian(times.m_Prepare), GetMedian(times.m_Record),
                GetMedian(times.m_Wait), GetMedian(times.m_Readback), GetPositionError(cpu, gpu));
        }
    }
}

// 1回の送信にまとめる量の影響を調べる。固定刻みの1回は5件のDispatchになる。
void MeasureSubmission(const GPUBackend& backend, const std::function<void()>& submit)
{
    std::printf("submission,particles,steps_per_submit,record_ms,wait_ms,total_ms\n");
    for (const int edge : {5, 16})
    {
        const auto particles = MakeBlock(edge);
        for (const std::uint32_t stepsPerSubmit : {1u, 2u, 4u, 10u, 0u})
        {
            Execution gpu;
            const auto times = MeasureGpu(backend, submit, particles, {Execution::Timing::Fixed, false}, stepsPerSubmit, gpu);
            std::printf("submission,%zu,%u,%.3f,%.3f,%.3f\n", particles.size(), stepsPerSubmit, GetMedian(times.m_Record),
                GetMedian(times.m_Wait), GetMedian(times.m_Total));
        }
    }
}

// Bufferの作成と読み戻しだけの時間。DirectX 12では、初期データの転送が読み戻し側に入る。
void MeasureTransfer(const GPUBackend& backend, const std::function<void()>& submit)
{
    std::printf("transfer,bytes,create_ms,readback_ms\n");
    for (const std::size_t bytes : {std::size_t{1} << 16, std::size_t{1} << 20, std::size_t{1} << 24})
    {
        const std::vector<std::byte> input(bytes, std::byte{1});
        std::vector<std::byte> output;
        std::vector<double> createTimes;
        std::vector<double> readbackTimes;
        for (int repeat = -1; repeat < Repeats; ++repeat)
        {
            const auto begin = Clock::now();
            const auto buffer = backend.m_Encoder->CreateStorageBuffer(bytes, input.data());
            const auto created = Clock::now();
            const auto readback = backend.m_Encoder->RequestBufferReadback(buffer, 0, bytes);
            Check(buffer != nullptr && readback != nullptr, "benchmark transfer");
            submit();
            WaitUntilReady([&]() { return readback->Poll(output); });
            const auto finished = Clock::now();
            Check(output == input, "benchmark transfer data");
            if (repeat >= 0)
            {
                createTimes.push_back(GetMilliseconds(begin, created));
                readbackTimes.push_back(GetMilliseconds(created, finished));
            }
        }
        std::printf("transfer,%zu,%.3f,%.3f\n", bytes, GetMedian(createTimes), GetMedian(readbackTimes));
    }
}
} // namespace

bool IsBenchmarkRequested(int argumentCount, char** pArguments)
{
    Check(argumentCount == 1 || (argumentCount == 2 && std::string_view(pArguments[1]) == "--benchmark"),
        "the only argument is --benchmark");
    return argumentCount == 2;
}

void RunGPUBackendBenchmark(const GPUBackend& backend, const std::function<void()>& submit)
{
    // 途中で止まっても、そこまでの結果を残す。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    MeasureSph(backend, submit);
    MeasureSubmission(backend, submit);
    MeasureTransfer(backend, submit);
}
