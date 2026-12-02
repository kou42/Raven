#pragma once

#include "Raven/Renderer/Compute/GPUComputeResources.h"

namespace Raven
{
// C4 の書き込み件数から、1次元 Dispatch と非 Indexed Draw の引数を GPU 上で作る。
class GPUIndirectArguments
{
public:
    GPUIndirectArguments(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    GPUIndirectArguments(const GPUIndirectArguments&) = delete;
    GPUIndirectArguments& operator=(const GPUIndirectArguments&) = delete;

    // capacity は後続処理が参照する一覧の実容量。生成 Shader 自体の Local Size は1。
    bool Prepare(RHIComputePipelineSpecification shader, std::uint32_t capacity,
        std::uint32_t consumerLocalSize, std::uint32_t verticesPerInstance);
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& writtenCount) const;
    // 直接実行への代替経路も含め、後続 Shader は EffectiveCount で範囲を制限する。
    bool Dispatch(RHIComputeCommandEncoder& encoder, const Ref<RHIComputePipeline>& pipeline,
        std::span<const RHIComputeBinding> bindings) const;
    bool Draw(RHIComputeCommandEncoder& encoder) const;
    const Ref<RHIComputeResource>& GetEffectiveCount() const;

private:
    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Dispatch;
    Ref<RHIComputeResource> m_Draw;
    Ref<RHIComputeResource> m_EffectiveCount;
    Ref<RHIComputeResource> m_Parameters;
    std::uint32_t m_Limit = 0;
    std::uint32_t m_GroupLimit = 0;
    std::uint32_t m_VerticesPerInstance = 0;
};
} // namespace Raven
