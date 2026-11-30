#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

namespace Raven
{
// Encoder と同じスレッド・Context で使用する。Context の破棄前に解放する。
class GPUComputeResources
{
public:
    GPUComputeResources(Ref<RHIComputeCommandEncoder> encoder, const RHIComputeCapabilities& capabilities);
    GPUComputeResources(const GPUComputeResources&) = delete;
    GPUComputeResources& operator=(const GPUComputeResources&) = delete;

    Ref<RHIComputePipeline> AcquirePipeline(const RHIComputePipelineSpecification& specification);
    const Ref<RHIComputeCommandEncoder>& GetEncoder() const;

    // count * stride を指定境界へ切り上げる。無効・容量超過なら 0。
    std::size_t QueryScratchBytes(std::size_t count, std::size_t stride, std::size_t alignment = 4) const;
    Ref<RHIComputeResource> AcquireScratch(std::size_t bytes);

    // 最後の利用を記録した直後に呼ぶ。Explicit Backend では QueueFrame の Recorder 内。
    bool RetireScratch(Ref<RHIComputeResource>& buffer);
    // 失敗・中断した貸し出しをプールから除外する。
    void DiscardScratch(Ref<RHIComputeResource>& buffer);

private:
    struct PipelineEntry
    {
        RHIComputePipelineSpecification m_Specification;
        Ref<RHIComputePipeline> m_Pipeline;
    };

    struct ScratchEntry
    {
        Ref<RHIComputeResource> m_Buffer;
        std::size_t m_Bytes;
        Ref<RHIComputeCompletion> m_Completion;
        bool m_IsLeased;
    };

    Ref<RHIComputeCommandEncoder> m_Encoder;
    std::size_t m_MaxBytes;
    std::vector<PipelineEntry> m_Pipelines;
    std::vector<ScratchEntry> m_Scratch;
};
} // namespace Raven
