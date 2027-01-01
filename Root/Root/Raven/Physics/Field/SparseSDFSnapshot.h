#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Physics/Field/DenseSDFGrid.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>

namespace Raven::ph
{
enum class SparseSDFSampleStatus { Valid, OutsideGrid, OutsideBand, MissingSupport };

// 帯域外や必要なタイルの欠損は照会失敗として返します。距離0で代用しません。
class SparseSDFSnapshot
{
public:
    static constexpr std::uint32_t TileWidth = 4;
    static constexpr std::size_t SamplesPerTile = TileWidth * TileWidth * TileWidth;
    using Tile = std::array<float, SamplesPerTile>;

    std::uint64_t GetGeneration() const;
    std::size_t GetTileCount() const;
    std::size_t GetPayloadBytes() const;
    bool IsSigned() const;
    const DenseSDFGrid& GetGrid() const;
    bool TryGetCell(const numerical::GridIndex& cell, float& distance) const;
    bool TrySample(math::Vec3 worldPosition, float& distance) const;
    // 距離は Valid のときだけ書き込みます。支持セル不足時は距離や符号を推定しません。
    SparseSDFSampleStatus Sample(math::Vec3 worldPosition, float& distance) const;

private:
    // 世代とタイルを確定できるのはGPU更新側だけです。前方宣言なので、このヘッダーはRHIへ依存しません。
    friend class SparseSDFUpdater;
    bool TryGetSupportCell(const numerical::GridIndex& cell, float& distance) const;
    DenseSDFGrid m_Grid;
    float m_Band = 0.0f;
    float m_Support = 0.0f;
    std::uint64_t m_Generation = 0;
    bool m_Signed = false;
    std::map<numerical::GridIndex, Ref<const Tile>> m_Tiles;
};

} // namespace Raven::ph
