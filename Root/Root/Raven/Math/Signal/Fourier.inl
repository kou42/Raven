#pragma once
#include "Raven/Math/MathConstants.h"
#include <bit>
#include <cstddef>
#include <utility>
namespace Raven::math
{
namespace detail
{
// sign = -1 が順変換、+1 が逆変換（正規化なし）の DFT です。
template<std::floating_point T>
std::vector<std::complex<T>> DftImpl(std::span<const std::complex<T>> input, T sign)
{
    const std::size_t count = input.size();
    std::vector<std::complex<T>> output(count);
    for (std::size_t k = 0; k < count; ++k)
    {
        std::complex<T> sum{};
        for (std::size_t n = 0; n < count; ++n)
        {
            // kn は N を法として縮約してから角度にします（kn が大きいと角度の丸め誤差が増えるため）。
            const std::size_t phase = (k * n) % count;
            const T angle = sign * TwoPiV<T> * static_cast<T>(phase) / static_cast<T>(count);
            sum += input[n] * std::polar(T(1), angle);
        }
        output[k] = sum;
    }
    return output;
}

template<std::floating_point T>
bool FftImpl(std::span<std::complex<T>> data, T sign)
{
    const std::size_t count = data.size();
    if (count == 0 || std::has_single_bit(count) == false)
    {
        return false;
    }
    // ビット反転順へ並べ替えると、以降のバタフライ演算を同じ配列上で行えます。
    for (std::size_t i = 1, j = 0; i < count; ++i)
    {
        std::size_t bit = count >> 1;
        for (; (j & bit) != 0; bit >>= 1)
        {
            j ^= bit;
        }
        j ^= bit;
        if (i < j)
        {
            std::swap(data[i], data[j]);
        }
    }
    for (std::size_t length = 2; length <= count; length <<= 1)
    {
        const std::size_t half = length / 2;
        for (std::size_t j = 0; j < half; ++j)
        {
            const std::complex<T> twiddle = std::polar(T(1), sign * TwoPiV<T> * static_cast<T>(j) / static_cast<T>(length));
            for (std::size_t start = 0; start < count; start += length)
            {
                const std::complex<T> even = data[start + j];
                const std::complex<T> odd = data[start + j + half] * twiddle;
                data[start + j] = even + odd;
                data[start + j + half] = even - odd;
            }
        }
    }
    return true;
}
}

template<std::floating_point T>
std::vector<std::complex<T>> Dft(std::span<const std::complex<T>> input)
{
    return detail::DftImpl(input, T(-1));
}

template<std::floating_point T>
std::vector<std::complex<T>> InverseDft(std::span<const std::complex<T>> input)
{
    std::vector<std::complex<T>> output = detail::DftImpl(input, T(1));
    const T scale = output.empty() == true ? T(1) : T(1) / static_cast<T>(output.size());
    for (std::complex<T>& value : output)
    {
        value *= scale;
    }
    return output;
}

template<std::floating_point T>
bool Fft(std::span<std::complex<T>> data)
{
    return detail::FftImpl(data, T(-1));
}

template<std::floating_point T>
bool InverseFft(std::span<std::complex<T>> data)
{
    if (detail::FftImpl(data, T(1)) == false)
    {
        return false;
    }
    const T scale = T(1) / static_cast<T>(data.size());
    for (std::complex<T>& value : data)
    {
        value *= scale;
    }
    return true;
}
}
