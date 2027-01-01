#pragma once

// 従来のincludeを維持する互換入口とGPU更新です。CPUの照会だけならSparseSDFSnapshot.hを使ってください。
#include "Raven/Physics/Field/DenseSDF.h"
#include "Raven/Physics/Field/SparseSDFSnapshot.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace Raven::ph
{
enum class SparseSDFUpdateStatus { Idle, Pending, BatchComplete, Published, Failed };

// 1回に1バッチだけをGPUに送ります。全バッチの完了まで前のSnapshotを公開します。
class SparseSDFUpdater
{
public:
    bool BeginUpdate(const DenseSDFSource& source, const DenseSDFGrid& grid, float band);
    bool PrepareBatch(RHIComputeCommandEncoder& encoder, RHIComputePipelineSpecification shader,
        std::uint32_t maxTiles);
    bool RecordBatch(RHIComputeCommandEncoder& encoder);
    SparseSDFUpdateStatus Poll();
    void Cancel();
    Ref<const SparseSDFSnapshot> GetSnapshot() const;
    std::size_t GetRemainingTileCount() const;
    std::size_t GetPreparedPayloadBytes() const;

private:
    using Candidates = std::map<RHIComputeExtent, std::vector<std::uint32_t>>;
    static Candidates BuildCandidates(const DenseSDFSource& source, const DenseSDFGrid& grid, float support);
    void Publish();
    void ResetBatch();
    void ResetUpdate();

    Ref<const SparseSDFSnapshot> m_Snapshot;
    std::optional<DenseSDFSource> m_Source;
    Candidates m_Candidates;

    Ref<SparseSDFSnapshot> m_Staged;
    std::optional<DenseSDFSource> m_NextSource;
    Candidates m_NextCandidates;
    std::vector<RHIComputeExtent> m_Dirty;
    std::size_t m_NextTile = 0;
    std::uint32_t m_BatchTiles = 0;
    std::size_t m_BatchBytes = 0;
    Ref<RHIComputePipeline> m_Pipeline;
    std::weak_ptr<const std::byte> m_EncoderIdentity;
    RHIComputePipelineSpecification m_Shader;
    Ref<RHIComputeResource> m_Input;
    Ref<RHIComputeResource> m_Output;
    std::size_t m_OutputCapacity = 0;
    Ref<RHIComputeReadback> m_Readback;
};

} // namespace Raven::ph
