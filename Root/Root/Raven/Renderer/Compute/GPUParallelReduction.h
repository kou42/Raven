#pragma once

#include "Raven/Renderer/Compute/GPUComputeResources.h"

namespace Raven
{
enum class GPUReductionType : std::uint32_t { Uint32, Float32 };
enum class GPUReductionOperation : std::uint32_t { Sum, Min, Max };

// 同一 Encoder 上で使う固定要素数・型・演算の計画。入力は先頭から count 個の連続した 32-bit 値。
// 結果は計画が所有する 4 byte Buffer に書き、同じ計画の次の記録で上書きする。
class GPUParallelReduction
{
public:
    GPUParallelReduction(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    ~GPUParallelReduction();
    GPUParallelReduction(const GPUParallelReduction&) = delete;
    GPUParallelReduction& operator=(const GPUParallelReduction&) = delete;

    bool Prepare(RHIComputePipelineSpecification shader, std::uint32_t count,
        GPUReductionType type, GPUReductionOperation operation);
    // Explicit Backend では Frame 記録前に呼ぶ。毎回の記録に対応する Scratch を借りる。
    bool PrepareScratch();
    // 入力に必要な容量の保証と直前の書き込みの同期は呼び出し側の責務。
    // 成功時は後続 Compute のための Storage Barrier まで記録する。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input);
    const Ref<RHIComputeResource>& GetResult() const;

private:
    struct Pass
    {
        std::uint32_t m_Groups;
        Ref<RHIComputeResource> m_Parameters;
    };

    void DiscardScratch();

    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Result;
    std::vector<Pass> m_Passes;
    std::array<std::size_t, 2> m_ScratchBytes{};
    std::array<Ref<RHIComputeResource>, 2> m_Scratch;
    bool m_IsScratchPrepared = false;
};
} // namespace Raven
