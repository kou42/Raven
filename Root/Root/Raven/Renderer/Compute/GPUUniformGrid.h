#pragma once

#include "Raven/Renderer/Compute/GPURadixSort.h"
#include "Raven/Renderer/Compute/GPUStreamCompaction.h"

namespace Raven
{
enum class GPUGridStorage { Dense, Sparse };

struct GPUGridPosition
{
    float m_X;
    float m_Y;
    float m_Z;
    float m_Padding;
};

struct GPUGridRange
{
    std::uint32_t m_Cell;
    std::uint32_t m_Begin;
    std::uint32_t m_End;
};

struct GPUGridDescription
{
    std::array<float, 3> m_Origin{};
    float m_CellSize = 1.0f;
    RHIComputeExtent m_Dimensions{};
    GPUGridStorage m_Storage = GPUGridStorage::Dense;
};

struct GPUGridShaders
{
    RHIComputePipelineSpecification m_Grid;
    RHIComputePipelineSpecification m_Scan;
    RHIComputePipelineSpecification m_Radix;
    RHIComputePipelineSpecification m_Compaction;
};

class GPUUniformGrid
{
public:
    GPUUniformGrid(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    GPUUniformGrid(const GPUUniformGrid&) = delete;
    GPUUniformGrid& operator=(const GPUUniformGrid&) = delete;

    // 全 Shader は Local Size 64。入力と出力の領域は位置数を基準に準備する。
    bool Prepare(GPUGridShaders shaders, const GPUGridDescription& description, std::uint32_t count);
    bool PrepareScratch();
    // 位置は連続する GPUGridPosition。先行書き込みと次の記録は呼び出し側が同期する。
    bool Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& positions);

    // 末尾を含まない Range と元位置 Index。セル内の順序は契約に含まない。
    const Ref<RHIComputeResource>& GetRanges() const;
    const Ref<RHIComputeResource>& GetIndices() const;
    Ref<RHIComputeResource> GetValidCount() const;
    // Dense は格子全体のセル数。Sparse は占有セル数。いずれも GPU 格納。
    Ref<RHIComputeResource> GetRangeCount() const;

private:
    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Ranges;
    Ref<RHIComputeResource> m_Indices;
    Ref<RHIComputeResource> m_PhaseData;
    Ref<RHIComputeResource> m_PointData;
    Ref<RHIComputeResource> m_CellOrValidCount;
    Ref<RHIComputeResource> m_EmptyInput;
    std::array<Ref<RHIComputeResource>, 7> m_Parameters;
    std::unique_ptr<GPUExclusiveScan> m_DenseScan;
    std::unique_ptr<GPURadixSort> m_SparseSort;
    std::unique_ptr<GPUStreamCompaction> m_SparseStarts;
    std::uint32_t m_Count = 0;
    std::uint32_t m_PointGroups = 0;
    std::uint32_t m_CellGroups = 0;
    bool m_IsScratchPrepared = false;
};
} // namespace Raven
