#pragma once

#include "Raven/Renderer/Compute/GPUExclusiveScan.h"

namespace Raven
{
// 非ゼロの uint32 フラグを元の順序で詰める。入力と同じ Encoder 上で使用する。
class GPUStreamCompaction
{
public:
    GPUStreamCompaction(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);

    // Compaction Shader の Local Size は 64。Scan Shader は scanWorkgroupSize に対応するものを渡す。
    bool Prepare(RHIComputePipelineSpecification shader, RHIComputePipelineSpecification scanShader,
        std::uint32_t count, std::uint32_t capacity, std::uint32_t scanWorkgroupSize);
    bool PrepareScratch();
    // 空入力では nullptr を渡す。入力容量と先行する書き込みの同期は呼び出し側で保証する。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& flags);

    // 有効範囲は [0, GetWrittenCount())。容量を超えた有効要素は元の順序で切り捨てる。
    const Ref<RHIComputeResource>& GetIndices() const;
    Ref<RHIComputeResource> GetTotalCount() const;
    const Ref<RHIComputeResource>& GetWrittenCount() const;

private:
    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    std::unique_ptr<GPUExclusiveScan> m_Scan;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Normalized;
    Ref<RHIComputeResource> m_Indices;
    Ref<RHIComputeResource> m_WrittenCount;
    Ref<RHIComputeResource> m_NormalizeParameters;
    Ref<RHIComputeResource> m_ScatterParameters;
    std::uint32_t m_Count = 0;
    std::uint32_t m_Groups = 0;
    bool m_IsScratchPrepared = false;
};
} // namespace Raven
