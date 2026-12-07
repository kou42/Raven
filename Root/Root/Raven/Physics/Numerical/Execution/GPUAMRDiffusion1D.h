#pragma once

#include "Raven/Physics/Numerical/Execution/GPUAMRGridResources.h"
#include "Raven/Renderer/Compute/GPUComputeResources.h"

namespace Raven::ph::numerical
{

// 固定2階層を1ステップ進める。Explicit RHI では Frame 前に準備し Frame 内で記録する。
class GPUAMRDiffusion1D final
{
public:
    GPUAMRDiffusion1D(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    GPUAMRDiffusion1D(const GPUAMRDiffusion1D&) = delete;
    GPUAMRDiffusion1D& operator=(const GPUAMRDiffusion1D&) = delete;
    // rootWidth はスナップショットの最粗セル幅。
    bool Prepare(const GPUAMRGridResources& input, double rootWidth, double diffusivity, double dt,
        RHIComputePipelineSpecification shader);
    bool Record(RHIComputeCommandEncoder& encoder);

    // 記録成功時のみ公開。階層順の FP32 セル値に続いて左右の正軸積分流束2語。
    Ref<RHIComputeResource> GetResult() const;
    std::size_t GetResultBytes() const;

private:
    enum class State { Empty, Prepared, Failed, Recorded };

    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    State m_State = State::Empty;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Levels;
    Ref<RHIComputeResource> m_Initial;
    Ref<RHIComputeResource> m_Intermediate;
    Ref<RHIComputeResource> m_Result;
    std::array<Ref<RHIComputeResource>, 3> m_Parameters;
    std::array<std::uint32_t, 3> m_Groups{};
    std::size_t m_ResultBytes = 0;
};

} // namespace Raven::ph::numerical
