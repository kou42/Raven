#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

#include <optional>

namespace Raven::ph::numerical
{

class AMRHierarchy1D;

class GPUAMRGridResources final
{
public:
    // メタデータは階層順に uint32 の4語（親セル先頭、セル数、FP32 要素オフセット、予約ゼロ）。
    // Explicit RHI では Frame 前に準備し、同じ Encoder の Context 内で使用する。
    static std::optional<GPUAMRGridResources> Prepare(const AMRHierarchy1D& hierarchy,
        RHIComputeCommandEncoder& encoder, const RHIComputeCapabilities& capabilities);
    std::size_t GetLevelBytes() const;
    std::size_t GetValueBytes() const;
    double GetTime() const;
    const Ref<RHIComputeResource>& GetLevels() const;
    const Ref<RHIComputeResource>& GetValues() const;

private:
    friend class GPUAMRDiffusion1D;
    GPUAMRGridResources() = default;
    std::weak_ptr<const std::byte> m_EncoderIdentity;
    std::uint32_t m_RootCellCount = 0;
    std::uint32_t m_FinestCellCount = 0;
    double m_MaxMagnitude = 0.0;
    std::size_t m_LevelBytes = 0;
    std::size_t m_ValueBytes = 0;
    double m_Time = 0.0;
    Ref<RHIComputeResource> m_Levels;
    Ref<RHIComputeResource> m_Values;
};

} // namespace Raven::ph::numerical
