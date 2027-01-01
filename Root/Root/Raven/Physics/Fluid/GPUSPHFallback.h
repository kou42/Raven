#pragma once

#include "Raven/Physics/Fluid/SPHExecution.h"

namespace Raven::ph
{
// 固定刻みを区間単位で確定します。OpenGLを使う間は同じContext上で呼び出してください。
// 読み戻しを伴うため、常駐描画のようにGPUだけで更新する経路とは用途が異なります。
class GPUSPHFallback
{
public:
    using Reason = SPHExecution::Reason;

    GPUSPHFallback() = default;
    GPUSPHFallback(const GPUSPHFallback&) = delete;
    GPUSPHFallback& operator=(const GPUSPHFallback&) = delete;

    bool Initialize(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
        std::span<const FluidParticle> particles, const SPHSettings& settings, float fixedDt,
        const std::string& shaderSource, Ref<const GPUSPHShaderBinaries> shaderBinaries = nullptr);
    bool Advance(uint32_t stepCount, std::chrono::milliseconds readbackTimeout = std::chrono::seconds(5));

    // 参照の寿命は次のInitializeまたはAdvanceまでです。
    std::span<const FluidParticle> GetConfirmedParticles() const;
    uint64_t GetCompletedSteps() const;
    double GetElapsedSeconds() const;
    Reason GetFallbackReason() const;

private:
    SPHExecution m_Execution;
};
} // namespace Raven::ph
