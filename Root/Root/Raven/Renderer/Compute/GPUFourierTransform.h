#pragma once

#include "Raven/Renderer/Compute/GPUComputeResources.h"

namespace Raven
{
// 固定長・バッチ FFT。各バッファ要素は 8 byte の実部、虚部です。
// 入力バッファを上書きします。バッチ間の領域は分離され、計画は準備した Encoder に属します。
class GPUFourierTransform
{
public:
    bool Prepare(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities,
        RHIComputePipelineSpecification shader, std::uint32_t length, std::uint32_t batches, bool isInverse);

    // 呼び出し側は GetRequiredBytes() 以上の領域と、入力の書き込み完了を保証します。
    // 後続の Compute 用に Storage Barrier を発行します。CPU 読み戻しの同期は呼び出し側が選びます。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& data) const;
    [[nodiscard]] std::size_t GetRequiredBytes() const;

private:
    Ref<GPUComputeResources> m_Resources;
    Ref<RHIComputePipeline> m_Pipeline;
    struct Pass
    {
        Ref<RHIComputeResource> m_Parameters;
        std::uint32_t m_Groups = 0;
    };
    std::vector<Pass> m_Passes;
    std::size_t m_RequiredBytes = 0;
};
}
