#pragma once
#include <algorithm>
namespace Raven::math::simd
{
template<std::size_t Width>
std::vector<AoSoAVector3Block<Width>> ToAoSoA(std::span<const DenseVector<float, 3>> source)
{
    const std::size_t blockCount = (source.size() + Width - 1) / Width;
    std::vector<AoSoAVector3Block<Width>> result(blockCount);
    for (std::size_t block = 0; block < blockCount; ++block)
    {
        AoSoAVector3Block<Width>& destination = result[block];
        for (std::size_t lane = 0; lane < Width; ++lane)
        {
            const std::size_t index = block * Width + lane;
            const bool isValid = index < source.size();
            destination.m_X[lane] = isValid == true ? source[index][0] : 0.0f;
            destination.m_Y[lane] = isValid == true ? source[index][1] : 0.0f;
            destination.m_Z[lane] = isValid == true ? source[index][2] : 0.0f;
        }
    }
    return result;
}

template<std::size_t Width>
std::vector<DenseVector<float, 3>> FromAoSoA(std::span<const AoSoAVector3Block<Width>> source, std::size_t count)
{
    const std::size_t clampedCount = std::min(count, source.size() * Width);
    std::vector<DenseVector<float, 3>> result(clampedCount);
    for (std::size_t index = 0; index < clampedCount; ++index)
    {
        const AoSoAVector3Block<Width>& block = source[index / Width];
        const std::size_t lane = index % Width;
        result[index] = DenseVector<float, 3>{block.m_X[lane], block.m_Y[lane], block.m_Z[lane]};
    }
    return result;
}
}
