#pragma once

#include "Raven/Renderer/Compute/GPUExclusiveScan.h"

namespace Raven
{
struct GPURadixPair
{
    std::uint32_t m_Key;
    std::uint32_t m_Value;
};

// Key の昇順。比較対象が等しい場合は入力の並びを保ち、Value はそのまま移動する。
class GPURadixSort
{
public:
    GPURadixSort(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    ~GPURadixSort();
    GPURadixSort(const GPURadixSort&) = delete;
    GPURadixSort& operator=(const GPURadixSort&) = delete;

    // Radix と Scan の Shader はどちらも Local Size 64。幅には 2 または 4 を指定する。
    bool Prepare(RHIComputePipelineSpecification shader, RHIComputePipelineSpecification scanShader,
        std::uint32_t count, std::uint32_t radixBits);
    bool PrepareScratch();
    // 空入力は nullptr。先行書き込みと結果の次回上書きは呼び出し側で順序付ける。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input);
    const Ref<RHIComputeResource>& GetResult() const;
    std::size_t GetScratchBytes() const;

private:
    struct Digit
    {
        Ref<RHIComputeResource> m_HistogramParameters;
        Ref<RHIComputeResource> m_ScatterParameters;
    };
    void DiscardScratch();

    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    std::unique_ptr<GPUExclusiveScan> m_Scan;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Result;
    Ref<RHIComputeResource> m_Ping;
    Ref<RHIComputeResource> m_Histogram;
    std::vector<Digit> m_Digits;
    std::size_t m_PairBytes = 0;
    std::size_t m_HistogramBytes = 0;
    std::uint32_t m_Groups = 0;
    bool m_IsScratchPrepared = false;
};
} // namespace Raven
