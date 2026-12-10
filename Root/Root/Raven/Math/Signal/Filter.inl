#pragma once
#include "Raven/Math/MathConstants.h"
#include <cmath>
#include <cstddef>
namespace Raven::math
{
// ===== LowPassFilter =====
template<std::floating_point T>
LowPassFilter<T>::LowPassFilter(T alpha)
    : m_Alpha((alpha > 0 && alpha <= 1) ? alpha : T(1))
{
}

template<std::floating_point T>
LowPassFilter<T> LowPassFilter<T>::FromCutoff(T cutoffFrequency, T sampleRate)
{
    if ((cutoffFrequency > 0) == false || (sampleRate > 0) == false)
    {
        return LowPassFilter(T(1));
    }
    const T rc = T(1) / (TwoPiV<T> * cutoffFrequency);
    const T dt = T(1) / sampleRate;
    return LowPassFilter(dt / (rc + dt));
}

template<std::floating_point T>
T LowPassFilter<T>::Process(T input)
{
    m_Output += m_Alpha * (input - m_Output);
    return m_Output;
}

template<std::floating_point T>
void LowPassFilter<T>::Reset(T output)
{
    m_Output = output;
}

template<std::floating_point T>
T LowPassFilter<T>::GetAlpha() const noexcept
{
    return m_Alpha;
}

// ===== HighPassFilter =====
template<std::floating_point T>
HighPassFilter<T>::HighPassFilter(T alpha)
    : m_Alpha((alpha >= 0 && alpha < 1) ? alpha : T(0))
{
}

template<std::floating_point T>
HighPassFilter<T> HighPassFilter<T>::FromCutoff(T cutoffFrequency, T sampleRate)
{
    if ((cutoffFrequency > 0) == false || (sampleRate > 0) == false)
    {
        return HighPassFilter(T(0));
    }
    const T rc = T(1) / (TwoPiV<T> * cutoffFrequency);
    const T dt = T(1) / sampleRate;
    return HighPassFilter(rc / (rc + dt));
}

template<std::floating_point T>
T HighPassFilter<T>::Process(T input)
{
    m_PreviousOutput = m_Alpha * (m_PreviousOutput + input - m_PreviousInput);
    m_PreviousInput = input;
    return m_PreviousOutput;
}

template<std::floating_point T>
void HighPassFilter<T>::Reset()
{
    m_PreviousInput = 0;
    m_PreviousOutput = 0;
}

template<std::floating_point T>
T HighPassFilter<T>::GetAlpha() const noexcept
{
    return m_Alpha;
}

// ===== Gaussian =====
template<std::floating_point T>
std::vector<T> GaussianKernel(T sigma, int radius)
{
    std::vector<T> kernel;
    if (std::isfinite(sigma) == false || sigma <= 0)
    {
        return kernel;
    }
    if (radius < 0)
    {
        radius = static_cast<int>(std::ceil(T(3) * sigma));
    }
    kernel.resize(static_cast<std::size_t>(2 * radius + 1));
    T total = 0;
    for (int i = -radius; i <= radius; ++i)
    {
        const T x = static_cast<T>(i);
        const T weight = std::exp(-(x * x) / (T(2) * sigma * sigma));
        kernel[static_cast<std::size_t>(i + radius)] = weight;
        total += weight;
    }
    // 連続のガウス関数を打ち切って離散化しているため、係数 1/(√(2π)σ) ではなく総和で割って正規化します。
    for (T& weight : kernel)
    {
        weight /= total;
    }
    return kernel;
}

template<std::floating_point T>
std::vector<T> GaussianFilter(std::span<const T> input, T sigma, int radius)
{
    const std::vector<T> kernel = GaussianKernel(sigma, radius);
    if (kernel.empty() == true || input.empty() == true)
    {
        return std::vector<T>(input.begin(), input.end());
    }
    const std::ptrdiff_t kernelRadius = static_cast<std::ptrdiff_t>(kernel.size() / 2);
    const std::ptrdiff_t last = static_cast<std::ptrdiff_t>(input.size()) - 1;
    std::vector<T> output(input.size(), T(0));
    for (std::ptrdiff_t i = 0; i <= last; ++i)
    {
        T sum = 0;
        for (std::ptrdiff_t k = -kernelRadius; k <= kernelRadius; ++k)
        {
            std::ptrdiff_t index = i + k;
            index = index < 0 ? 0 : (index > last ? last : index);
            sum += kernel[static_cast<std::size_t>(k + kernelRadius)] * input[static_cast<std::size_t>(index)];
        }
        output[static_cast<std::size_t>(i)] = sum;
    }
    return output;
}
}
