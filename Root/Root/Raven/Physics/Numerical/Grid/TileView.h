#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace Raven::ph::numerical
{

// 8³ の内部セルと 1 セル分の halo を持つ X 最速バッファの非所有参照。
// 7 点演算に必要な面のみを準備するため、辺・角の値を参照しない。
class TileView
{
public:
    static constexpr std::uint32_t TileWidth = 8;
    static constexpr std::uint32_t StorageWidth = TileWidth + 2;
    static constexpr std::size_t SampleCount = TileWidth * TileWidth * TileWidth;
    static constexpr std::size_t StorageCount = StorageWidth * StorageWidth * StorageWidth;
    using Samples = std::span<const double, StorageCount>;

    explicit TileView(Samples samples) : m_Samples(samples) {}
    Samples GetSamples() const { return m_Samples; }

private:
    Samples m_Samples;
};

} // namespace Raven::ph::numerical
