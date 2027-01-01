#include "Raven/Physics/Fluid/GPUSPHFallback.h"

namespace Raven::ph
{
bool GPUSPHFallback::Initialize(const Ref<RHIComputeCommandEncoder>& encoder,
    const RHIComputeCapabilities& capabilities, std::span<const FluidParticle> particles,
    const SPHSettings& settings, float fixedDt, const std::string& shaderSource,
    Ref<const GPUSPHShaderBinaries> shaderBinaries)
{
    const SPHExecution::GpuDevice device{encoder, capabilities, shaderSource, std::nullopt, std::move(shaderBinaries)};
    return m_Execution.Initialize(particles, settings, fixedDt, PhysicsExecutionMode::Auto, &device);
}

bool GPUSPHFallback::Advance(uint32_t stepCount, std::chrono::milliseconds readbackTimeout)
{
    return m_Execution.Advance(stepCount, readbackTimeout);
}

std::span<const FluidParticle> GPUSPHFallback::GetConfirmedParticles() const
{
    return m_Execution.GetConfirmedParticles();
}

uint64_t GPUSPHFallback::GetCompletedSteps() const
{
    return m_Execution.GetCompletedSteps();
}

double GPUSPHFallback::GetElapsedSeconds() const
{
    return m_Execution.GetElapsedSeconds();
}

GPUSPHFallback::Reason GPUSPHFallback::GetFallbackReason() const
{
    return m_Execution.GetSelectionReason();
}
} // namespace Raven::ph
