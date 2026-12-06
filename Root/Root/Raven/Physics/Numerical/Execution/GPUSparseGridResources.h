#pragma once

#include "Raven/Renderer/RHI/RHICompute.h"

#include <optional>

namespace Raven::ph::numerical
{

class SparseTileGrid;

// 作成時のアクティブ順で座標とセル値を保持する GPU リソース。
class GPUSparseGridResources final
{
public:
    // Explicit RHI では Frame 前に準備する。作成中は格子を変更しない。
    static std::optional<GPUSparseGridResources> Prepare(const SparseTileGrid& grid,
        RHIComputeCommandEncoder& encoder, const RHIComputeCapabilities& capabilities);

    std::size_t GetTileCount() const;
    std::size_t GetCoordinateBytes() const;
    std::size_t GetValueBytes() const;
    // 同じ Encoder の Context で利用し、その破棄前に解放する。
    const Ref<RHIComputeResource>& GetCoordinates() const;
    const Ref<RHIComputeResource>& GetValues() const;

private:
    GPUSparseGridResources(std::size_t tileCount, Ref<RHIComputeResource> coordinates, Ref<RHIComputeResource> values);

    std::size_t m_TileCount;
    Ref<RHIComputeResource> m_Coordinates;
    Ref<RHIComputeResource> m_Values;
};

} // namespace Raven::ph::numerical
