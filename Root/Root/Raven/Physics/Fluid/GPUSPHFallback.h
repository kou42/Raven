#pragma once

#include <chrono>
#include <optional>

#include "Raven/Physics/Fluid/GPUSPH.h"
#include "Raven/Physics/Fluid/SPHSolver.h"

namespace Raven::ph
{
// 固定刻みを区間単位で確定します。OpenGLを使う間は同じContext上で呼び出してください。
// 読み戻しを伴うため、常駐描画のようにGPUだけで更新する経路とは用途が異なります。
class GPUSPHFallback
{
public:
    enum class Reason
    {
        None,
        Unsupported,
        CapacityExceeded,
        PrepareFailed,
        DispatchFailed,
        ReadbackFailed,
        ReadbackTimedOut,
        InvalidSnapshot
    };

    GPUSPHFallback() = default;
    GPUSPHFallback(const GPUSPHFallback&) = delete;
    GPUSPHFallback& operator=(const GPUSPHFallback&) = delete;

    bool Initialize(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
        std::span<const FluidParticle> particles, const SPHSettings& settings, float fixedDt,
        const std::string& shaderSource);
    bool Advance(uint32_t stepCount, std::chrono::milliseconds readbackTimeout = std::chrono::seconds(5));

    // 参照の寿命は次のInitializeまたはAdvanceまでです。
    std::span<const FluidParticle> GetConfirmedParticles() const;
    uint64_t GetCompletedSteps() const;
    double GetElapsedSeconds() const;
    Reason GetFallbackReason() const;

private:
    Reason RunGpuBatch(uint32_t stepCount, std::chrono::milliseconds timeout, std::span<FluidParticle> output);

    std::optional<GPUSPH> m_Gpu;
    SPHSolver m_Cpu;
    std::vector<FluidParticle> m_ConfirmedParticles;
    float m_FixedDt = 0.0f;
    uint64_t m_CompletedSteps = 0u;
    Reason m_Reason = Reason::None;
    bool m_IsInitialized = false;
};
} // namespace Raven::ph
