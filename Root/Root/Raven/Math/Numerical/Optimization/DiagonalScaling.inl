#pragma once

#include <cmath>

namespace Raven::math
{
template<std::floating_point T>
std::optional<DiagonalScaling<T>> DiagonalScaling<T>::FromDiagonal(std::span<const T> diagonal)
{
    if (diagonal.empty() == true)
    {
        return std::nullopt;
    }
    DiagonalScaling scaling;
    scaling.m_InverseDiagonal.reserve(diagonal.size());
    for (const T value : diagonal)
    {
        // 非正の対角は M を正定値にせず、逆数があふれる対角（非正規数など）は Apply の結果を非有限にするため、どちらも受け付けません。
        const T inverse = T(1) / value;
        if (std::isfinite(value) == false || (value > 0) == false || std::isfinite(inverse) == false)
        {
            return std::nullopt;
        }
        scaling.m_InverseDiagonal.push_back(inverse);
    }
    return scaling;
}

template<std::floating_point T>
bool DiagonalScaling<T>::Apply(std::span<const T>, std::span<const T> residual, std::span<T> output) const
{
    if (residual.size() != m_InverseDiagonal.size() || output.size() != m_InverseDiagonal.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < residual.size(); ++i)
    {
        output[i] = residual[i] * m_InverseDiagonal[i];
    }
    return true;
}

template<std::floating_point T>
std::size_t DiagonalScaling<T>::GetSize() const
{
    return m_InverseDiagonal.size();
}
}
