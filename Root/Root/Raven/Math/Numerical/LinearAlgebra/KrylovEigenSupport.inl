#pragma once

#include <algorithm>
#include <cmath>
#include <random>

namespace Raven::math::detail
{
template<std::floating_point T>
void KrylovStartVector(std::span<T> output, std::uint32_t seed)
{
    std::mt19937 engine(seed);
    for (T& value : output)
    {
        value = T(double(engine()) / 4294967296.0 - 0.5);
    }
}

template<std::floating_point T>
T KrylovOrthogonalize(std::span<const T> basis, std::size_t count, std::span<T> vector, std::span<T> coefficients)
{
    const std::size_t size = vector.size();
    std::fill_n(coefficients.begin(), count, T{});
    for (std::size_t pass = 0; pass < 2; ++pass)
    {
        for (std::size_t j = 0; j < count; ++j)
        {
            const T* pBasis = basis.data() + j * size;
            T dot{};
            for (std::size_t i = 0; i < size; ++i)
            {
                dot = std::fma(pBasis[i], vector[i], dot);
            }
            coefficients[j] += dot;
            for (std::size_t i = 0; i < size; ++i)
            {
                vector[i] = std::fma(-dot, pBasis[i], vector[i]);
            }
        }
    }
    T norm{};
    for (const T value : vector)
    {
        norm = std::fma(value, value, norm);
    }
    return std::sqrt(norm);
}

template<std::floating_point T>
void KrylovTransformBasis(std::span<T> basis, std::size_t size, std::size_t rows, std::span<const T> transform,
    std::size_t stride, std::size_t columns, std::span<T> chunk)
{
    if (columns == 0)
    {
        return;
    }
    const std::size_t chunkRows = std::max<std::size_t>(1, chunk.size() / columns);
    for (std::size_t begin = 0; begin < size; begin += chunkRows)
    {
        const std::size_t end = std::min(size, begin + chunkRows);
        const std::size_t count = end - begin;
        // chunk[c·count + (r − begin)] = Σ_j V[j][r]·Q[j][c]。
        std::fill_n(chunk.begin(), count * columns, T{});
        for (std::size_t j = 0; j < rows; ++j)
        {
            const T* pBasis = basis.data() + j * size + begin;
            for (std::size_t c = 0; c < columns; ++c)
            {
                const T factor = transform[j * stride + c];
                if (factor == T{})
                {
                    continue;
                }
                T* pChunk = chunk.data() + c * count;
                for (std::size_t r = 0; r < count; ++r)
                {
                    pChunk[r] = std::fma(factor, pBasis[r], pChunk[r]);
                }
            }
        }
        for (std::size_t c = 0; c < columns; ++c)
        {
            std::copy_n(chunk.data() + c * count, count, basis.data() + c * size + begin);
        }
    }
}
}
