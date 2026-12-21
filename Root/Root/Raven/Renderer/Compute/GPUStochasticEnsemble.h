#pragma once
#include "Raven/Renderer/Compute/GPUComputeResources.h"
#include "Raven/Math/Stochastic/OrnsteinUhlenbeck.h"

namespace Raven
{
enum class GPUStochasticOutput : std::uint32_t
{
    Terminal,
    CounterWords,
    FixedNormal
};

struct GPUStochasticConfig
{
    math::stochastic::OrnsteinUhlenbeckConfig<double> m_Process{2, 1, .5};
    double m_DeltaTime = 1. / 64;
    double m_Initial = 0;
    std::uint32_t m_PathCount = 65536;
    std::uint32_t m_Stream = 682;
    GPUStochasticOutput m_Output = GPUStochasticOutput::Terminal;
};

// 一度だけ記録する GPU 計画です。呼び出し側は completion まで計画を保持します。
class GPUStochasticEnsemble
{
  public:
    GPUStochasticEnsemble(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities);
    GPUStochasticEnsemble(const GPUStochasticEnsemble&) = delete;
    GPUStochasticEnsemble& operator=(const GPUStochasticEnsemble&) = delete;
    bool Prepare(RHIComputePipelineSpecification shader, const GPUStochasticConfig& config);
    bool Record(RHIComputeCommandEncoder& encoder);
    const Ref<RHIComputeResource>& GetResult() const;
    std::size_t GetUploadBytes() const;
    static std::uint32_t CounterWord(std::uint32_t counter, std::uint32_t stream);
    static float ReferenceTerminal(const GPUStochasticConfig& config, std::uint32_t path);

  private:
    struct Pass
    {
        std::uint32_t m_Groups;
        Ref<RHIComputeResource> m_Parameters;
    };
    enum class State
    {
        Empty,
        Prepared,
        Recorded,
        Failed
    };
    Ref<GPUComputeResources> m_Resources;
    RHIComputeCapabilities m_Capabilities;
    Ref<RHIComputePipeline> m_Pipeline;
    Ref<RHIComputeResource> m_Buffer;
    Ref<RHIComputeResource> m_Result;
    std::vector<Pass> m_Passes;
    State m_State = State::Empty;
};
} // namespace Raven
