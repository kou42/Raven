#pragma once

#include "Raven/Renderer/Compute/GPUComputeResources.h"

namespace Raven
{
enum class GPUHistogramMode : std::uint32_t { GlobalAtomic = 1, Workgroup = 2 };

// uint32 の入力値を Bin 番号として数える。範囲外の値は集計から除外する。
class GPUHistogram
{
public:
    GPUHistogram(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    GPUHistogram(const GPUHistogram&) = delete;
    GPUHistogram& operator=(const GPUHistogram&) = delete;

    // count と 1〜256 の Bin 数を固定する。Shader は Local Size 64 でコンパイルする。
    bool Prepare(RHIComputePipelineSpecification shader, std::uint32_t count,
        std::uint32_t binCount, GPUHistogramMode mode);
    // 空入力では nullptr。入力容量と先行書き込みの同期は呼び出し側が保証する。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input) const;
    // 先頭 binCount 個が Bin の件数、最後の1要素が有効入力数。次回 Record で上書きする。
    const Ref<RHIComputeResource>& GetResult() const;

private:
    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Result;
    Ref<RHIComputeResource> m_DummyInput;
    Ref<RHIComputeResource> m_ClearParameters;
    Ref<RHIComputeResource> m_AccumulateParameters;
    Ref<RHIComputeResource> m_FinalizeParameters;
    std::uint32_t m_Count = 0;
    std::uint32_t m_Groups = 0;
};
} // namespace Raven
