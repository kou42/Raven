#pragma once

#include "Raven/Math/MathConstants.h"
#include "Raven/Math/SIMD/SimdConfig.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <limits>

namespace Raven::math
{
namespace detail
{
template<class A, class B>
bool FftSpansOverlap(std::span<A> a, std::span<B> b)
{
    const std::less<const void*> before;
    return a.empty() == false && b.empty() == false &&
        before(a.data(), b.data() + b.size()) && before(b.data(), a.data() + a.size());
}
}

template<std::floating_point T>
std::optional<FftPlan<T>> FftPlan<T>::Create(std::size_t size)
{
    if (size == 0 || size > std::bit_floor(std::numeric_limits<std::size_t>::max()) / 2)
    {
        return std::nullopt;
    }
    const bool isRadix2 = std::has_single_bit(size);
    const auto count = isRadix2 ? size : std::bit_ceil(2 * size - 1);
    FftPlan plan;
    if (count > plan.m_BitReverse.max_size() || count > plan.m_Kernel.max_size())
    {
        return std::nullopt;
    }
    plan.m_Size = size;
    plan.m_BitReverse.resize(count);
    plan.m_Twiddles.resize(count / 2);
    for (std::size_t i = 1; i < count; ++i)
    {
        plan.m_BitReverse[i] = (plan.m_BitReverse[i >> 1] >> 1) | ((i & 1) * (count / 2));
    }
    for (std::size_t i = 0; i < count / 2; ++i)
    {
        plan.m_Twiddles[i] = std::polar(T{1}, -TwoPiV<T> * (static_cast<T>(i) / static_cast<T>(count)));
    }
    if (isRadix2 == false)
    {
        plan.m_Chirp.resize(size);
        plan.m_Kernel.resize(count);
        std::size_t square = 0;
        const std::size_t modulus = 2 * size;
        for (std::size_t i = 0; i < size; ++i)
        {
            // i² を直接掛けず、奇数の和として位相を 2N で縮約します。
            plan.m_Chirp[i] = std::polar(T{1}, -PiV<T> * (static_cast<T>(square) / static_cast<T>(size)));
            const auto kernel = std::conj(plan.m_Chirp[i]);
            plan.m_Kernel[i] = kernel;
            if (i > 0)
            {
                plan.m_Kernel[count - i] = kernel;
            }
            const auto increment = 2 * i + 1;
            square = square >= modulus - increment ? square - (modulus - increment) : square + increment;
        }
        plan.Radix2(plan.m_Kernel, FftExecution::Scalar);
    }
    return plan;
}

template<std::floating_point T>
std::size_t FftPlan<T>::GetSize() const
{
    return m_BitReverse.empty() ? 0 : m_Size;
}

template<std::floating_point T>
std::size_t FftPlan<T>::GetScratchSize() const
{
    return m_Kernel.size();
}

template<std::floating_point T>
constexpr bool FftPlan<T>::HasSimd()
{
    return RAVEN_SIMD_X86 != 0 && std::same_as<T, float>;
}

template<std::floating_point T>
void FftPlan<T>::Radix2(std::span<std::complex<T>> data, FftExecution execution) const
{
    const auto count = data.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto target = m_BitReverse[i];
        if (i < target)
        {
            std::swap(data[i], data[target]);
        }
    }
    for (std::size_t length = 2; length <= count; length *= 2)
    {
        const auto half = length / 2;
        const auto step = count / length;
        for (std::size_t start = 0; start < count; start += length)
        {
            std::size_t j = 0;
#if RAVEN_SIMD_X86
            if constexpr (std::same_as<T, float>)
            {
                if (execution == FftExecution::Simd)
                {
                    for (; j + 1 < half; j += 2)
                    {
                        // std::complex<float> の連続配置で、二つのバタフライを同時に処理します。
                        auto* pEven = reinterpret_cast<float*>(&data[start + j]);
                        auto* pOdd = reinterpret_cast<float*>(&data[start + j + half]);
                        const auto a = _mm_loadu_ps(pEven);
                        const auto b = _mm_loadu_ps(pOdd);
                        const auto w0 = m_Twiddles[j * step];
                        const auto w1 = m_Twiddles[(j + 1) * step];
                        const auto real = _mm_setr_ps(w0.real(), w0.real(), w1.real(), w1.real());
                        const auto imag = _mm_setr_ps(-w0.imag(), w0.imag(), -w1.imag(), w1.imag());
                        const auto reversed = _mm_shuffle_ps(b, b, _MM_SHUFFLE(2, 3, 0, 1));
                        const auto product = _mm_add_ps(_mm_mul_ps(b, real), _mm_mul_ps(reversed, imag));
                        _mm_storeu_ps(pEven, _mm_add_ps(a, product));
                        _mm_storeu_ps(pOdd, _mm_sub_ps(a, product));
                    }
                }
            }
#endif
            (void)execution;
            for (; j < half; ++j)
            {
                const auto even = data[start + j];
                const auto odd = data[start + j + half] * m_Twiddles[j * step];
                data[start + j] = even + odd;
                data[start + j + half] = even - odd;
            }
        }
    }
}

template<std::floating_point T>
void FftPlan<T>::Forward(
    std::span<std::complex<T>> data, std::span<std::complex<T>> scratch, FftExecution execution) const
{
    if (m_Chirp.empty() == true)
    {
        Radix2(data, execution);
        return;
    }
    std::ranges::fill(scratch, std::complex<T>{});
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        scratch[i] = data[i] * m_Chirp[i];
    }
    Radix2(scratch, execution);
    for (std::size_t i = 0; i < scratch.size(); ++i)
    {
        scratch[i] = std::conj(scratch[i] * m_Kernel[i]);
    }
    Radix2(scratch, execution);
    const T scale = T{1} / static_cast<T>(scratch.size());
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        data[i] = std::conj(scratch[i]) * scale * m_Chirp[i];
    }
}

template<std::floating_point T>
bool FftPlan<T>::Execute(std::span<std::complex<T>> data, std::span<std::complex<T>> scratch,
    FftDirection direction, FftExecution execution) const
{
    if (data.size() != m_Size || scratch.size() < GetScratchSize() || m_BitReverse.empty() == true)
    {
        return false;
    }
    scratch = scratch.first(GetScratchSize());
    if (detail::FftSpansOverlap(data, scratch) == true)
    {
        return false;
    }
    if (direction == FftDirection::Inverse)
    {
        for (auto& value : data)
        {
            value = std::conj(value);
        }
    }
    Forward(data, scratch, execution);
    if (direction == FftDirection::Inverse)
    {
        const T scale = T{1} / static_cast<T>(data.size());
        for (auto& value : data)
        {
            value = std::conj(value) * scale;
        }
    }
    return true;
}

template<std::floating_point T>
bool FftPlan<T>::ExecuteReal(std::span<const T> input, std::span<std::complex<T>> output,
    std::span<std::complex<T>> scratch, FftExecution execution) const
{
    if (input.size() != m_Size || output.size() != m_Size / 2 + 1 || scratch.size() < m_Size + GetScratchSize() ||
        detail::FftSpansOverlap(input, scratch) || detail::FftSpansOverlap(output, scratch) ||
        detail::FftSpansOverlap(input, output))
    {
        return false;
    }
    const auto line = scratch.first(m_Size);
    std::ranges::copy(input, line.begin());
    if (Execute(line, scratch.subspan(m_Size), FftDirection::Forward, execution) == false)
    {
        return false;
    }
    std::ranges::copy(line.first(output.size()), output.begin());
    output.front().imag(T{});
    if (m_Size % 2 == 0)
    {
        output.back().imag(T{});
    }
    return true;
}

template<std::floating_point T>
bool FftPlan<T>::ExecuteInverseReal(std::span<const std::complex<T>> input, std::span<T> output,
    std::span<std::complex<T>> scratch, FftExecution execution) const
{
    if (output.size() != m_Size || input.size() != m_Size / 2 + 1 || scratch.size() < m_Size + GetScratchSize() ||
        detail::FftSpansOverlap(input, scratch) || detail::FftSpansOverlap(output, scratch) ||
        detail::FftSpansOverlap(input, output) || input.front().imag() != T{} ||
        (m_Size % 2 == 0 && input.back().imag() != T{}))
    {
        return false;
    }
    const auto line = scratch.first(m_Size);
    std::ranges::copy(input, line.begin());
    for (std::size_t i = input.size(); i < m_Size; ++i)
    {
        line[i] = std::conj(line[m_Size - i]);
    }
    if (Execute(line, scratch.subspan(m_Size), FftDirection::Inverse, execution) == false)
    {
        return false;
    }
    std::ranges::transform(line, output.begin(), [](const auto& value) { return value.real(); });
    return true;
}
}
