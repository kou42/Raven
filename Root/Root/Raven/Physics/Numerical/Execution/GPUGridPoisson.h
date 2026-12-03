#pragma once

#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Renderer/Compute/GPUParallelReduction.h"

namespace Raven::ph::numerical
{

// 一つの求解に対応する常駐計画。生成・準備・記録を同じ Encoder / Context で行う。
// Explicit Backend では Prepare を Frame 前、Record を QueueFrame の Recorder 内から呼ぶ。
class GPUGridPoisson
{
public:
    GPUGridPoisson(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);

    // rhs は PoissonOperator::PrepareRhs の結果。初期解はゼロ。係数を FP32 に変換して転送する。
    bool Prepare(const PoissonOperator& op, std::span<const double> rhs, RHIComputePipelineSpecification stencilShader,
        RHIComputePipelineSpecification reductionShader);
    // 固定反復の重み付き Jacobi と最大絶対残差を記録する。Readback は呼び出し側が要求する。
    bool Record(RHIComputeCommandEncoder& encoder, std::uint32_t iterations);
    const Ref<RHIComputeResource>& GetSolution() const;
    const Ref<RHIComputeResource>& GetMaximumResidual() const;
    std::size_t GetUploadBytes() const;

private:
    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    GPUParallelReduction m_Reduction;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Rows;
    std::array<Ref<RHIComputeResource>, 2> m_Values;
    std::array<Ref<RHIComputeResource>, 2> m_Parameters;
    Ref<RHIComputeResource> m_Residual;
    Ref<RHIComputeResource> m_Solution;
    Ref<RHIComputeResource> m_MaximumResidual;
    std::size_t m_UploadBytes = 0;
    std::uint32_t m_Groups = 0;
    bool m_IsPrepared = false;
    bool m_HasRecorded = false;
};

} // namespace Raven::ph::numerical
