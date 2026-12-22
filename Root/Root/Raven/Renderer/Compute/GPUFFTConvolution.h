#pragma once
#include "Raven/Renderer/Compute/GPUFourierTransform.h"
#include <span>
namespace Raven
{
class GPUFFTConvolution
{
  public:
    bool Prepare(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities,
                 RHIComputePipelineSpecification fft, RHIComputePipelineSpecification multiply, std::uint32_t length,
                 std::uint32_t batches, std::span<const float> input, std::span<const float> kernel);
    bool Record(RHIComputeCommandEncoder& encoder);
    [[nodiscard]] const Ref<RHIComputeResource>& GetResult() const;
    [[nodiscard]] std::size_t GetRequiredBytes() const;

  private:
    struct Pass
    {
        Ref<RHIComputeResource> m_Parameters;
        std::uint32_t m_Groups;
    };
    Ref<GPUComputeResources> m_Resources;
    GPUFourierTransform m_Forward, m_KernelFFT, m_Inverse;
    Ref<RHIComputePipeline> m_Multiply;
    Ref<RHIComputeResource> m_Data, m_Kernel, m_Result;
    std::vector<Pass> m_Passes;
    bool m_WasRecorded = false;
};
} // namespace Raven
