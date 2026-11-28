#include "Raven/Physics/Fluid/GPUSPHFallback.h"

#include <cmath>
#include <limits>
#include <thread>

namespace Raven::ph
{
bool GPUSPHFallback::Initialize(const Ref<RHIComputeCommandEncoder>& encoder,
    const RHIComputeCapabilities& capabilities, std::span<const FluidParticle> particles,
    const SPHSettings& settings, float fixedDt, const std::string& shaderSource)
{
    if (std::isfinite(fixedDt) == false || fixedDt <= 0.0f)
    {
        return false;
    }
    // 前回の確定状態が入力でも、コピーを先に取ってから差し替えます。
    std::vector<FluidParticle> initial(particles.begin(), particles.end());
    m_IsInitialized = false;
    m_CompletedSteps = 0u;
    m_Reason = Reason::None;
    m_ConfirmedParticles.swap(initial);
    m_Gpu.emplace();
    auto fixedSettings = settings;
    fixedSettings.StableTimeStepEnabled = false;
    m_Cpu.SetSettings(fixedSettings);
    m_FixedDt = fixedDt;
    switch (m_Gpu->PrepareFixedStep(encoder, capabilities, m_ConfirmedParticles, m_Cpu.GetSettings(),
        fixedDt, shaderSource))
    {
    case GPUSPH::PrepareResult::Ready:
        break;
    case GPUSPH::PrepareResult::Unsupported:
        m_Reason = Reason::Unsupported;
        break;
    case GPUSPH::PrepareResult::CapacityExceeded:
        m_Reason = Reason::CapacityExceeded;
        break;
    case GPUSPH::PrepareResult::Failed:
        m_Reason = Reason::PrepareFailed;
        break;
    }
    if (m_Reason != Reason::None)
    {
        m_Gpu.reset();
    }
    m_IsInitialized = true;
    return true;
}

GPUSPHFallback::Reason GPUSPHFallback::RunGpuBatch(uint32_t stepCount, std::chrono::milliseconds timeout,
    std::span<FluidParticle> output)
{
    for (uint32_t step = 0u; step < stepCount; ++step)
    {
        if (m_Gpu->DispatchFixedStep() == false)
        {
            return Reason::DispatchFailed;
        }
    }

    const auto tickets = m_Gpu->RequestStepReadback();
    if (tickets.m_Particles == nullptr || tickets.m_Dynamics == nullptr)
    {
        return Reason::ReadbackFailed;
    }
    std::vector<std::byte> particleBytes;
    std::vector<std::byte> dynamicsBytes;
    const auto start = std::chrono::steady_clock::now();
    auto particleStatus = RHIComputeReadbackStatus::Pending;
    auto dynamicsStatus = RHIComputeReadbackStatus::Pending;
    while (true)
    {
        if (particleStatus == RHIComputeReadbackStatus::Pending)
        {
            particleStatus = tickets.m_Particles->Poll(particleBytes);
        }
        if (dynamicsStatus == RHIComputeReadbackStatus::Pending)
        {
            dynamicsStatus = tickets.m_Dynamics->Poll(dynamicsBytes);
        }
        if (particleStatus == RHIComputeReadbackStatus::Failed || dynamicsStatus == RHIComputeReadbackStatus::Failed)
        {
            return Reason::ReadbackFailed;
        }
        if (particleStatus == RHIComputeReadbackStatus::Ready && dynamicsStatus == RHIComputeReadbackStatus::Ready)
        {
            break;
        }
        if (std::chrono::steady_clock::now() - start >= timeout)
        {
            return Reason::ReadbackTimedOut;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // 全バッファとGPUエラー状態が揃ってから出力へ書きます。
    return GPUSPH::DecodeStep(particleBytes, dynamicsBytes, output) ? Reason::None : Reason::InvalidSnapshot;
}

bool GPUSPHFallback::Advance(uint32_t stepCount, std::chrono::milliseconds readbackTimeout)
{
    if (m_IsInitialized == false || readbackTimeout.count() < 0
        || stepCount > std::numeric_limits<uint64_t>::max() - m_CompletedSteps)
    {
        return false;
    }
    if (stepCount == 0u || m_ConfirmedParticles.empty())
    {
        m_CompletedSteps += stepCount;
        return true;
    }

    // 確定状態はいずれのSolverにも直接渡さず、全区間が成功してから時刻と一緒に更新します。
    auto next = m_ConfirmedParticles;
    if (m_Reason == Reason::None)
    {
        // GPUが途中まで進んだ後に例外が起きても、再試行が同じGPU状態を進めないようにします。
        m_Reason = Reason::DispatchFailed;
        try
        {
            m_Reason = RunGpuBatch(stepCount, readbackTimeout, next);
        }
        catch (...)
        {
            m_Gpu.reset();
            throw;
        }
        if (m_Reason != Reason::None)
        {
            m_Gpu.reset();
            next = m_ConfirmedParticles;
        }
    }
    if (m_Reason != Reason::None)
    {
        for (uint32_t step = 0u; step < stepCount; ++step)
        {
            m_Cpu.Step(next, m_FixedDt);
        }
    }
    m_ConfirmedParticles.swap(next);
    m_CompletedSteps += stepCount;
    return true;
}

std::span<const FluidParticle> GPUSPHFallback::GetConfirmedParticles() const
{
    return m_ConfirmedParticles;
}

uint64_t GPUSPHFallback::GetCompletedSteps() const
{
    return m_CompletedSteps;
}

double GPUSPHFallback::GetElapsedSeconds() const
{
    return static_cast<double>(m_CompletedSteps) * m_FixedDt;
}

GPUSPHFallback::Reason GPUSPHFallback::GetFallbackReason() const
{
    return m_Reason;
}
} // namespace Raven::ph
