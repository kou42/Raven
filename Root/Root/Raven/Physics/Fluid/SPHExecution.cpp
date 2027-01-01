#include "Raven/Physics/Fluid/SPHExecution.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <thread>

namespace Raven::ph
{
namespace
{
bool IsFinite(const math::Vec3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool HasFiniteParticles(std::span<const FluidParticle> particles)
{
    return std::all_of(particles.begin(), particles.end(), [](const auto& particle)
    {
        return IsFinite(particle.Position) && IsFinite(particle.Velocity) && IsFinite(particle.Force)
            && std::isfinite(particle.Mass) && std::isfinite(particle.Density) && std::isfinite(particle.Pressure);
    });
}

bool ShouldPreferCpu(const SPHExecution::GpuDevice* pDevice, bool isGpuActive = false)
{
    if (pDevice == nullptr || pDevice->m_AutoCost.has_value() == false)
    {
        return false;
    }
    const auto& cost = *pDevice->m_AutoCost;
    return std::isfinite(cost.m_CpuMilliseconds) && cost.m_CpuMilliseconds > 0.0 &&
        std::isfinite(cost.m_GpuMilliseconds) && cost.m_GpuMilliseconds > 0.0 &&
        std::isfinite(cost.m_TransitionMilliseconds) && cost.m_TransitionMilliseconds >= 0.0 &&
        (isGpuActive ? cost.m_CpuMilliseconds + cost.m_TransitionMilliseconds < cost.m_GpuMilliseconds :
            cost.m_CpuMilliseconds <= cost.m_GpuMilliseconds + cost.m_TransitionMilliseconds);
}
}

SPHExecution::Reason SPHExecution::PrepareGpu(GPUSPH& gpu, const GpuDevice* pDevice,
    std::span<const FluidParticle> particles, const SPHSettings& settings, float interval, Requirements requirements,
    PhysicsExecutionMode mode)
{
    if (requirements.m_RequiresExternalCoupling)
    {
        return Reason::UnsupportedFeature;
    }
    if (pDevice == nullptr || pDevice->m_Encoder == nullptr || pDevice->m_Capabilities.Supported == false)
    {
        return Reason::Unsupported;
    }
    if (mode == PhysicsExecutionMode::Auto && ShouldPreferCpu(pDevice))
    {
        return Reason::CpuLowerMeasuredCost;
    }
    const auto result = requirements.m_Timing == Timing::Adaptive
        ? gpu.PrepareAdaptiveFrame(pDevice->m_Encoder, pDevice->m_Capabilities, particles, settings, interval,
            pDevice->m_ShaderSource, pDevice->m_ShaderBinaries.get())
        : gpu.PrepareFixedStep(pDevice->m_Encoder, pDevice->m_Capabilities, particles, settings, interval,
            pDevice->m_ShaderSource, false, GPUSPH::Neighborhood::LinkedCell, pDevice->m_ShaderBinaries.get());
    switch (result)
    {
    case GPUSPH::PrepareResult::Ready: return Reason::None;
    case GPUSPH::PrepareResult::Unsupported: return Reason::Unsupported;
    case GPUSPH::PrepareResult::CapacityExceeded: return Reason::CapacityExceeded;
    case GPUSPH::PrepareResult::Failed: return Reason::PrepareFailed;
    }
    return Reason::PrepareFailed;
}

bool SPHExecution::Initialize(std::span<const FluidParticle> particles, const SPHSettings& settings, float interval,
    PhysicsExecutionMode mode, const GpuDevice* pGpuDevice, Requirements requirements)
{
    if (std::isfinite(interval) == false || interval <= 0.0f || HasFiniteParticles(particles) == false)
    {
        m_LastError = Reason::InvalidArgument;
        return false;
    }
    std::vector<FluidParticle> initial(particles.begin(), particles.end());
    auto solverSettings = settings;
    solverSettings.StableTimeStepEnabled = requirements.m_Timing == Timing::Adaptive;
    SPHSolver cpu(solverSettings);
    std::optional<GPUSPH> gpu;
    Reason reason = Reason::None;
    if (mode != PhysicsExecutionMode::CPU)
    {
        reason = PrepareGpu(gpu.emplace(), pGpuDevice, initial, cpu.GetSettings(), interval, requirements, mode);
        if (reason != Reason::None)
        {
            if (mode == PhysicsExecutionMode::GPU)
            {
                if (m_Interval == 0.0f)
                {
                    m_RequestedMode = mode;
                    m_SelectionReason = reason;
                }
                m_LastError = reason;
                return false;
            }
            gpu.reset();
        }
    }

    m_Cpu = std::move(cpu);
    m_Gpu = std::move(gpu);
    m_ConfirmedParticles.swap(initial);
    m_Requirements = requirements;
    m_Interval = interval;
    m_CompletedSteps = 0u;
    m_PendingSteps = 0u;
    m_RequestedMode = mode;
    m_Backend = m_Gpu.has_value() ? Backend::GPU : Backend::CPU;
    m_SelectionReason = reason;
    m_LastError = Reason::None;
    return true;
}

bool SPHExecution::SwitchMode(PhysicsExecutionMode mode, const GpuDevice* pGpuDevice, std::chrono::milliseconds timeout)
{
    if (m_Interval <= 0.0f || timeout.count() < 0)
    {
        m_LastError = Reason::InvalidArgument;
        return false;
    }
    if (m_Requirements.m_Timing == Timing::Adaptive)
    {
        if (m_Backend != Backend::None && mode == m_RequestedMode)
        {
            m_LastError = Reason::None;
            return true;
        }
        m_LastError = Reason::UnsupportedFeature;
        return false;
    }
    // 再評価は呼び出し側が要求した境界だけで行い、計測揺れごとの切り替えを避けます。
    const bool shouldPreferCpu = mode == PhysicsExecutionMode::Auto && ShouldPreferCpu(pGpuDevice, m_Gpu.has_value());
    if (m_Gpu.has_value() && mode != PhysicsExecutionMode::CPU && shouldPreferCpu == false)
    {
        m_RequestedMode = mode;
        m_LastError = Reason::None;
        return true;
    }
    if (mode == PhysicsExecutionMode::CPU || (m_Gpu.has_value() && shouldPreferCpu))
    {
        if (m_PendingSteps != 0u)
        {
            // 明示切り替えの転送が失敗しても、GPUの未確定区間は再照会できるよう保持します。
            auto next = m_ConfirmedParticles;
            m_LastError = ReadCheckpoint(timeout, next);
            if (m_LastError != Reason::None)
            {
                return false;
            }
            m_ConfirmedParticles.swap(next);
            m_CompletedSteps += m_PendingSteps;
            m_PendingSteps = 0u;
        }
        m_Gpu.reset();
        m_Backend = Backend::CPU;
        m_SelectionReason = shouldPreferCpu ? Reason::CpuLowerMeasuredCost : Reason::None;
    }
    else
    {
        GPUSPH gpu;
        const auto reason = PrepareGpu(gpu, pGpuDevice, m_ConfirmedParticles, m_Cpu.GetSettings(), m_Interval, m_Requirements, mode);
        if (reason != Reason::None && mode == PhysicsExecutionMode::GPU)
        {
            m_LastError = reason;
            return false;
        }
        if (reason == Reason::None)
        {
            m_Gpu.emplace(std::move(gpu));
        }
        m_Backend = m_Gpu.has_value() ? Backend::GPU : Backend::CPU;
        m_SelectionReason = reason;
    }
    m_RequestedMode = mode;
    m_LastError = Reason::None;
    return true;
}

bool SPHExecution::Advance(uint32_t count, std::chrono::milliseconds timeout)
{
    if (timeout.count() < 0)
    {
        m_LastError = Reason::InvalidArgument;
        return false;
    }
    if (AdvanceResident(count) == false)
    {
        return false;
    }
    if (count == 0u)
    {
        return true;
    }
    try
    {
        return Checkpoint(timeout);
    }
    catch (...)
    {
        // Advanceを再試行して、既にDispatchした区間を二重に積み増すことを防ぎます。
        if (m_PendingSteps != 0u)
        {
            m_Gpu.reset();
            m_PendingSteps = 0u;
            m_Backend = Backend::None;
            m_LastError = Reason::ReadbackFailed;
            m_SelectionReason = m_LastError;
        }
        throw;
    }
}

bool SPHExecution::AdvanceResident(uint32_t count)
{
    if (m_Backend == Backend::None || count > std::numeric_limits<uint32_t>::max() - m_PendingSteps
        || static_cast<uint64_t>(count) + m_PendingSteps > std::numeric_limits<uint64_t>::max() - m_CompletedSteps)
    {
        m_LastError = Reason::InvalidArgument;
        return false;
    }
    m_LastError = Reason::None;
    if (count == 0u || m_ConfirmedParticles.empty())
    {
        m_CompletedSteps += count;
        return true;
    }
    if (m_Backend == Backend::CPU)
    {
        auto next = m_ConfirmedParticles;
        if (AdvanceCpu(next, count) == false)
        {
            m_LastError = Reason::InvalidSnapshot;
            return false;
        }
        m_ConfirmedParticles.swap(next);
        m_CompletedSteps += count;
        return true;
    }

    try
    {
        for (uint32_t step = 0u; step < count; ++step)
        {
            Ref<RHIComputeTimestamp> unusedTimestamp;
            const bool isDispatched = m_Requirements.m_Timing == Timing::Adaptive
                ? m_Gpu->DispatchAdaptiveFrame(unusedTimestamp) : m_Gpu->DispatchFixedStep();
            if (isDispatched == false)
            {
                return RecoverGpu(Reason::DispatchFailed, m_PendingSteps + count);
            }
        }
    }
    catch (...)
    {
        // GPUが部分的に進んだ可能性があるため、再試行には確定状態からの再準備が必要です。
        m_Gpu.reset();
        m_PendingSteps = 0u;
        m_Backend = Backend::None;
        m_LastError = Reason::DispatchFailed;
        m_SelectionReason = m_LastError;
        throw;
    }
    m_PendingSteps += count;
    return true;
}

bool SPHExecution::Checkpoint(std::chrono::milliseconds timeout)
{
    if (m_Backend == Backend::None || timeout.count() < 0)
    {
        m_LastError = Reason::InvalidArgument;
        return false;
    }
    if (m_PendingSteps == 0u)
    {
        return true;
    }
    auto next = m_ConfirmedParticles;
    const auto reason = ReadCheckpoint(timeout, next);
    if (reason != Reason::None)
    {
        return RecoverGpu(reason, m_PendingSteps);
    }
    m_ConfirmedParticles.swap(next);
    m_CompletedSteps += m_PendingSteps;
    m_PendingSteps = 0u;
    m_LastError = Reason::None;
    return true;
}

SPHExecution::Reason SPHExecution::ReadCheckpoint(std::chrono::milliseconds timeout, std::span<FluidParticle> output)
{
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
            return GPUSPH::DecodeStep(particleBytes, dynamicsBytes, output) && HasFiniteParticles(output)
                ? Reason::None : Reason::InvalidSnapshot;
        }
        if (std::chrono::steady_clock::now() - start >= timeout)
        {
            return Reason::ReadbackTimedOut;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

bool SPHExecution::AdvanceCpu(std::vector<FluidParticle>& particles, uint32_t count)
{
    for (uint32_t step = 0u; step < count; ++step)
    {
        m_Cpu.Step(particles, m_Interval);
        if (HasFiniteParticles(particles) == false)
        {
            return false;
        }
    }
    return true;
}

bool SPHExecution::RecoverGpu(Reason reason, uint32_t count)
{
    m_Gpu.reset();
    m_PendingSteps = 0u;
    m_LastError = reason;
    m_SelectionReason = reason;
    m_Backend = Backend::None;
    if (m_RequestedMode != PhysicsExecutionMode::Auto || m_Requirements.m_Timing != Timing::Fixed)
    {
        return false;
    }
    // 一部だけ実行したGPU状態は破棄し、最後の確定状態から未確定区間をすべて再計算します。
    auto next = m_ConfirmedParticles;
    if (AdvanceCpu(next, count) == false)
    {
        m_LastError = Reason::InvalidSnapshot;
        return false;
    }
    m_ConfirmedParticles.swap(next);
    m_CompletedSteps += count;
    m_Backend = Backend::CPU;
    return true;
}

bool SPHExecution::ReplaceCpuParticles(std::span<const FluidParticle> particles)
{
    if (m_Backend != Backend::CPU || particles.size() != m_ConfirmedParticles.size()
        || HasFiniteParticles(particles) == false)
    {
        m_LastError = Reason::InvalidArgument;
        return false;
    }
    std::vector<FluidParticle> next(particles.begin(), particles.end());
    m_ConfirmedParticles.swap(next);
    m_LastError = Reason::None;
    return true;
}

PhysicsExecutionMode SPHExecution::GetRequestedMode() const { return m_RequestedMode; }
SPHExecution::Backend SPHExecution::GetBackend() const { return m_Backend; }
SPHExecution::Reason SPHExecution::GetSelectionReason() const { return m_SelectionReason; }
SPHExecution::Reason SPHExecution::GetLastError() const { return m_LastError; }
std::span<const FluidParticle> SPHExecution::GetConfirmedParticles() const { return m_ConfirmedParticles; }
Ref<RHIComputeResource> SPHExecution::GetParticleBuffer() const { return m_Gpu.has_value() ? m_Gpu->GetParticleBuffer() : nullptr; }
uint64_t SPHExecution::GetCompletedSteps() const { return m_CompletedSteps; }
uint32_t SPHExecution::GetPendingSteps() const { return m_PendingSteps; }
double SPHExecution::GetElapsedSeconds() const { return static_cast<double>(m_CompletedSteps) * m_Interval; }
} // namespace Raven::ph
