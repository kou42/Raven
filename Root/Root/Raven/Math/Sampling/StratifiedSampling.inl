#pragma once
#include "Raven/Math/Random/RandomDistribution.h"
#include "Raven/Math/Sampling/LowDiscrepancy.h"
namespace Raven::math
{
template<std::floating_point T>
std::vector<T> StratifiedSamples1D(std::size_t count)
{
    std::vector<T> samples;
    samples.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        samples.push_back((static_cast<T>(i) + T(0.5)) / static_cast<T>(count));
    }
    return samples;
}

template<std::floating_point T>
std::vector<DenseVector<T, 2>> StratifiedSamples2D(std::size_t countX, std::size_t countY)
{
    std::vector<DenseVector<T, 2>> samples;
    samples.reserve(countX * countY);
    for (std::size_t j = 0; j < countY; ++j)
    {
        for (std::size_t i = 0; i < countX; ++i)
        {
            samples.push_back(DenseVector<T, 2>{(static_cast<T>(i) + T(0.5)) / static_cast<T>(countX), (static_cast<T>(j) + T(0.5)) / static_cast<T>(countY)});
        }
    }
    return samples;
}

template<std::floating_point T, RandomEngine E>
std::vector<T> JitteredSamples1D(E& engine, std::size_t count)
{
    std::vector<T> samples;
    samples.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        // 層の上端に丸められると隣の層（または 1）に入るため、[0,1) の契約を保つよう切り下げます。
        samples.push_back(detail::ClampBelowOne((static_cast<T>(i) + Random01<T>(engine)) / static_cast<T>(count)));
    }
    return samples;
}

template<std::floating_point T, RandomEngine E>
std::vector<DenseVector<T, 2>> JitteredSamples2D(E& engine, std::size_t countX, std::size_t countY)
{
    std::vector<DenseVector<T, 2>> samples;
    samples.reserve(countX * countY);
    for (std::size_t j = 0; j < countY; ++j)
    {
        for (std::size_t i = 0; i < countX; ++i)
        {
            const T x = (static_cast<T>(i) + Random01<T>(engine)) / static_cast<T>(countX);
            const T y = (static_cast<T>(j) + Random01<T>(engine)) / static_cast<T>(countY);
            samples.push_back(DenseVector<T, 2>{detail::ClampBelowOne(x), detail::ClampBelowOne(y)});
        }
    }
    return samples;
}
}
