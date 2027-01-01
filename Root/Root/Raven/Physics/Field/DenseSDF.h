#pragma once

// 従来のincludeを維持する互換入口とGPU生成です。CPUだけで使う場合は次の2ヘッダーを直接includeしてください。
#include "Raven/Physics/Field/DenseSDFGrid.h"
#include "Raven/Physics/Field/DenseSDFSource.h"
#include "Raven/Renderer/RHI/RHICompute.h"

#include <type_traits>

namespace Raven::ph
{

// CPU格子のSizeをDispatchやTexture作成へそのまま渡すため、型が分かれた場合はここで検出します。
static_assert(std::is_same_v<RHIComputeExtent, numerical::GridIndex>);

// Phase 05では同じ距離を3D ImageとReadback用Bufferへ書きます。生成と描画の同期は
// RecordのBarrierで行い、CPUからの取得はチケットがReadyになった後に行います。
class DenseSDFGenerator
{
public:
    bool Prepare(RHIComputeCommandEncoder& encoder, RHIComputePipelineSpecification shader,
        const DenseSDFSource& source, const DenseSDFGrid& grid);
    Ref<RHIComputeReadback> Record(RHIComputeCommandEncoder& encoder) const;
    bool RecordTexture(RHIComputeCommandEncoder& encoder) const;
    const Ref<RHIComputeResource>& GetTexture() const;
    const DenseSDFGrid& GetGrid() const;
    bool IsSigned() const;

private:
    Ref<RHIComputePipeline> m_Pipeline;
    std::weak_ptr<const std::byte> m_EncoderIdentity;
    RHIComputePipelineSpecification m_Shader;
    Ref<RHIComputeResource> m_Input;
    Ref<RHIComputeResource> m_Distances;
    Ref<RHIComputeResource> m_Texture;
    RHIComputeExtent m_Groups{};
    std::size_t m_Bytes = 0;
    DenseSDFGrid m_Grid;
    bool m_Signed = false;
};

} // namespace Raven::ph
