#pragma once

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
bool IsValidHaarTransform(std::span<T> data, std::span<T> scratch)
{
    return std::has_single_bit(data.size()) && scratch.size() >= data.size() &&
        FftSpansOverlap(data, scratch.first(data.size())) == false &&
        std::ranges::all_of(data, [](T value) { return std::isfinite(value); });
}
}

template<std::floating_point T>
bool HaarTransform(std::span<T> data, std::span<T> scratch)
{
    if (detail::IsValidHaarTransform(data, scratch) == false)
    {
        return false;
    }
    constexpr T factor = InvSqrt2V<T>;
    for (std::size_t width = data.size(); width > 1; width /= 2)
    {
        const auto half = width / 2;
        for (std::size_t i = 0; i < half; ++i)
        {
            // 最初に各項を正規化することで、和や差だけが先にオーバーフローするのを避けます。
            const T a = data[2 * i] * factor;
            const T b = data[2 * i + 1] * factor;
            scratch[i] = a + b;
            scratch[i + half] = a - b;
            if (std::isfinite(scratch[i]) == false || std::isfinite(scratch[i + half]) == false)
            {
                return false;
            }
        }
        std::ranges::copy(scratch.first(width), data.begin());
    }
    return true;
}

template<std::floating_point T>
bool InverseHaarTransform(std::span<T> data, std::span<T> scratch)
{
    if (detail::IsValidHaarTransform(data, scratch) == false)
    {
        return false;
    }
    constexpr T factor = InvSqrt2V<T>;
    for (std::size_t half = 1; half < data.size(); half *= 2)
    {
        for (std::size_t i = 0; i < half; ++i)
        {
            const T mean = data[i] * factor;
            const T detail = data[i + half] * factor;
            scratch[2 * i] = mean + detail;
            scratch[2 * i + 1] = mean - detail;
            if (std::isfinite(scratch[2 * i]) == false || std::isfinite(scratch[2 * i + 1]) == false)
            {
                return false;
            }
        }
        std::ranges::copy(scratch.first(2 * half), data.begin());
    }
    return true;
}

template<std::floating_point T>
DctPlan<T>::DctPlan(FftPlan<T> fft, std::vector<std::complex<T>> phases)
    : m_Fft(std::move(fft)), m_Phases(std::move(phases))
{
}

template<std::floating_point T>
std::optional<DctPlan<T>> DctPlan<T>::Create(std::size_t size)
{
    if (size == 0 || size > std::numeric_limits<std::size_t>::max() / 2)
    {
        return std::nullopt;
    }
    auto fft = FftPlan<T>::Create(2 * size);
    if (fft.has_value() == false)
    {
        return std::nullopt;
    }
    std::vector<std::complex<T>> phases(size);
    for (std::size_t k = 0; k < size; ++k)
    {
        const T angle = PiV<T> * T{0.5} * (static_cast<T>(k) / static_cast<T>(size));
        phases[k] = std::polar(T{1}, angle);
    }
    return DctPlan(std::move(*fft), std::move(phases));
}

template<std::floating_point T>
std::size_t DctPlan<T>::GetSize() const
{
    return m_Fft.GetSize() / 2;
}

template<std::floating_point T>
std::size_t DctPlan<T>::GetScratchSize() const
{
    return m_Fft.GetSize() + m_Fft.GetScratchSize();
}

template<std::floating_point T>
bool DctPlan<T>::Execute(std::span<T> data, std::span<std::complex<T>> scratch,
    FftDirection direction, FftExecution execution) const
{
    const auto size = GetSize();
    if (size == 0 || data.size() != size || scratch.size() < GetScratchSize() ||
        detail::FftSpansOverlap(data, scratch) == true ||
        std::ranges::all_of(data, [](T value) { return std::isfinite(value); }) == false)
    {
        return false;
    }
    if (size == 1)
    {
        return true;
    }
    const auto fftData = scratch.first(2 * size);
    const auto fftScratch = scratch.subspan(2 * size);
    const T inputScale = T{2} * std::sqrt(static_cast<T>(size));
    if (direction == FftDirection::Forward)
    {
        // 2N で鏡映した信号を 1/(2√N) 倍します。DC を先に縮め、FFT 内でのあふれを抑えます。
        for (std::size_t i = 0; i < size; ++i)
        {
            fftData[i] = data[i] / inputScale;
            fftData[fftData.size() - 1 - i] = fftData[i];
        }
        if (m_Fft.Execute(fftData, fftScratch, direction, execution) == false)
        {
            return false;
        }
        fftData[0] = fftData[0].real();
        for (std::size_t k = 1; k < size; ++k)
        {
            fftData[k] = (fftData[k] * std::conj(m_Phases[k])).real() * Sqrt2V<T>;
        }
    }
    else
    {
        // 非 DC 係数の補正を戻し、Nyquist をゼロとして共役対称な 2N スペクトルを復元します。
        fftData[0] = data[0];
        fftData[size] = T{};
        for (std::size_t k = 1; k < size; ++k)
        {
            fftData[k] = m_Phases[k] * (data[k] * InvSqrt2V<T>);
            fftData[fftData.size() - k] = std::conj(fftData[k]);
        }
        if (m_Fft.Execute(fftData, fftScratch, direction, execution) == false)
        {
            return false;
        }
        for (auto& value : fftData.first(size))
        {
            value = value.real() * inputScale;
        }
    }
    const auto output = fftData.first(size);
    for (const auto& value : output)
    {
        if (std::isfinite(value.real()) == false)
        {
            return false;
        }
    }
    std::ranges::transform(output, data.begin(), [](auto value) { return value.real(); });
    return true;
}
}
