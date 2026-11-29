#pragma once

#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Physics/Fluid/SPHSettings.h"
#include "Raven/Renderer/RHI/RHICompute.h"

namespace Raven::ph
{
class GPUSPH
{
public:
    enum class PrepareResult { Ready, Unsupported, CapacityExceeded, Failed };

    // EncoderとGPUリソースはOpenGL Contextの破棄より前に解放します。
    PrepareResult Prepare(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& capabilities,
        std::span<const FluidParticle> particles, float smoothingRadius, const std::string& shaderSource);
    PrepareResult PrepareFixedStep(const Ref<RHIComputeCommandEncoder>& encoder,
        const RHIComputeCapabilities& capabilities, std::span<const FluidParticle> particles,
        const SPHSettings& settings, float deltaTime, const std::string& shaderSource,
        bool shouldCollectCounters = false);
    PrepareResult PrepareAdaptiveFrame(const Ref<RHIComputeCommandEncoder>& encoder,
        const RHIComputeCapabilities& capabilities, std::span<const FluidParticle> particles,
        const SPHSettings& settings, float frameDeltaTime, const std::string& shaderSource);
    enum class Pass { Clear, Build, Density, Force, Integrate, CFLBegin, CFLReduce, CFLChoose, Count };
    struct PassTimestamps
    {
        // Adaptive Frameでは発行したスロット順に保持します。
        std::array<std::vector<Ref<RHIComputeTimestamp>>, static_cast<std::size_t>(Pass::Count)> m_Queries;
    };
    bool DispatchAdaptiveFrame(Ref<RHIComputeTimestamp>& timestamp, PassTimestamps* pPassTimestamps = nullptr);
    struct AdaptiveStatistics
    {
        uint32_t m_Substeps = 0u;
        float m_MinimumDt = 0.0f;
        bool m_HasReachedLimit = false;
    };
    Ref<RHIComputeReadback> RequestAdaptiveStatistics();
    static bool DecodeAdaptiveStatistics(std::span<const std::byte> bytes, AdaptiveStatistics& statistics);

    bool DispatchFixedStep();
    bool DispatchFixedStep(PassTimestamps& passTimestamps);
    bool DispatchFixedStep(Ref<RHIComputeTimestamp>& timestamp, PassTimestamps* pPassTimestamps = nullptr);
    // 描画用SSBOは粒子ごとにvec4(位置・Mass)とvec4(速度)の順で並びます。
    Ref<RHIComputeResource> GetParticleBuffer() const;
    uint32_t GetParticleCount() const;
    std::uint64_t GetInitialUploadBytes() const;

    struct NeighborhoodCounters
    {
        std::uint64_t m_CandidateNeighbors = 0u;
        std::uint64_t m_ActualNeighbors = 0u;
        uint32_t m_CellCount = 0u;
        uint32_t m_OccupiedCells = 0u;
        uint32_t m_MaxCellParticles = 0u;
    };
    // 最新のDensityパスを計測します。転送したデータは再初期化する前に解釈してください。
    Ref<RHIComputeReadback> RequestNeighborhoodCounters();
    bool DecodeNeighborhoodCounters(std::span<const std::byte> bytes, NeighborhoodCounters& counters) const;

    struct StepReadback
    {
        Ref<RHIComputeReadback> m_Particles;
        Ref<RHIComputeReadback> m_Dynamics;
    };
    StepReadback RequestStepReadback();
    static bool DecodeStep(std::span<const std::byte> particleBytes, std::span<const std::byte> dynamicsBytes,
        std::span<FluidParticle> particles);

    bool DispatchDensity(Ref<RHIComputeTimestamp>& timestamp);
    Ref<RHIComputeReadback> RequestDensityReadback();
    static bool DecodeDensity(std::span<const std::byte> bytes, std::span<float> densities);

private:
    PrepareResult PrepareInternal(const Ref<RHIComputeCommandEncoder>& encoder,
        const RHIComputeCapabilities& capabilities, std::span<const FluidParticle> particles,
        const SPHSettings& settings, float deltaTime, const std::string& shaderSource,
        uint32_t adaptiveSubsteps = 0u, bool shouldCollectCounters = false);
    bool RecordPass(RHIComputeCommandEncoder& encoder, Pass pass, std::span<const RHIComputeBinding> bindings,
        const RHIComputeExtent& groups, PassTimestamps* pPassTimestamps) const;
    bool RecordParticlePasses(RHIComputeCommandEncoder& encoder, bool advancesParticles,
        PassTimestamps* pPassTimestamps) const;
    bool Dispatch(bool advancesParticles, Ref<RHIComputeTimestamp>* pTimestamp, PassTimestamps* pPassTimestamps = nullptr);

    Ref<RHIComputeCommandEncoder> m_Encoder;
    std::array<Ref<RHIComputePipeline>, 8> m_Pipelines;
    std::array<Ref<RHIComputeResource>, 5> m_Resources;
    uint32_t m_ParticleCount = 0u;
    uint32_t m_CellCount = 0u;
    uint32_t m_AdaptiveSubsteps = 0u;
    bool m_IsReady = false;
    bool m_HasDensity = false;
    bool m_HasStep = false;
    bool m_CanAdvance = false;
    bool m_ShouldCollectCounters = false;
};
} // namespace Raven::ph
