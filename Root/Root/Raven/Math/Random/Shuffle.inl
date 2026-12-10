#pragma once
#include "Raven/Math/Random/RandomDistribution.h"
#include <cstddef>
#include <utility>
namespace Raven::math
{
template<class TValue, RandomEngine E>
void Shuffle(E& engine, std::span<TValue> values)
{
    if (values.size() < 2)
    {
        return;
    }
    for (std::size_t i = values.size() - 1; i > 0; --i)
    {
        const std::size_t j = RandomRangeInt<std::size_t>(engine, 0, i);
        using std::swap;
        swap(values[i], values[j]);
    }
}
}
