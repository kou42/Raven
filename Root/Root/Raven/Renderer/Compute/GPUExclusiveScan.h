#pragma once

#include "Raven/Renderer/Compute/GPUComputeResources.h"

namespace Raven
{
// 同一 Encoder 上の uint32 Exclusive Scan。加算は 2^32 を法とする。
// 入力には連続した count 要素を用意し、処理結果の消費と次の記録を順序付ける。
class GPUExclusiveScan
{
public:
    GPUExclusiveScan(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    ~GPUExclusiveScan();
    GPUExclusiveScan(const GPUExclusiveScan&) = delete;
    GPUExclusiveScan& operator=(const GPUExclusiveScan&) = delete;

    // シェーダーは workgroupSize と同じローカルサイズでコンパイルする。
    bool Prepare(RHIComputePipelineSpecification shader, std::uint32_t count, std::uint32_t workgroupSize);
    std::size_t GetScratchBytes() const;
    bool PrepareScratch();
    // 空入力は nullptr を渡す。Prefix の有効要素数は 0、Total には 0 を記録する。
    // 成功時は Prefix と Total を後続 Compute が読み取れる Storage Barrier を記録済み。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input);
    const Ref<RHIComputeResource>& GetPrefix() const;
    const Ref<RHIComputeResource>& GetTotal() const;

private:
    friend class GPURadixSort;
    bool RecordInternal(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input, bool shouldRetireScratch);

    struct Level
    {
        std::uint32_t m_Groups = 0;
        std::size_t m_Bytes = 0;
        Ref<RHIComputeResource> m_ScanParameters;
        Ref<RHIComputeResource> m_OffsetParameters;
        Ref<RHIComputeResource> m_Sums;
        Ref<RHIComputeResource> m_Prefix;
    };

    void DiscardScratch();

    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_EmptyInput;
    Ref<RHIComputeResource> m_Prefix;
    Ref<RHIComputeResource> m_Total;
    std::vector<Level> m_Levels;
    std::size_t m_ScratchBytes = 0;
    bool m_IsScratchPrepared = false;
};
} // namespace Raven
