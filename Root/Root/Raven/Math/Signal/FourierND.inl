#pragma once

namespace Raven::math
{
template<std::floating_point T>
bool FftND(std::span<std::complex<T>> data, std::span<const FftPlan<T>> axes,
    std::span<const std::size_t> strides, std::span<std::complex<T>> scratch,
    FftDirection direction, FftExecution execution)
{
    if (axes.size() < 2 || axes.size() > 3 || axes.size() != strides.size() || data.empty() == true ||
        detail::FftSpansOverlap(data, scratch) == true)
    {
        return false;
    }
    std::size_t extent = 1;
    std::size_t elements = 1;
    for (std::size_t axis = axes.size(); axis > 0;)
    {
        --axis;
        const auto length = axes[axis].GetSize();
        const auto stride = strides[axis];
        if (length == 0 || stride < extent || length - 1 > (data.size() - extent) / stride ||
            scratch.size() < length + axes[axis].GetScratchSize())
        {
            return false;
        }
        extent += (length - 1) * stride;
        elements *= length;
    }
    for (std::size_t axis = axes.size(); axis > 0;)
    {
        --axis;
        const auto length = axes[axis].GetSize();
        const auto line = scratch.first(length);
        for (std::size_t i = 0; i < elements / length; ++i)
        {
            std::size_t coordinates = i;
            std::size_t offset = 0;
            for (std::size_t other = axes.size(); other > 0;)
            {
                --other;
                if (other != axis)
                {
                    const auto width = axes[other].GetSize();
                    offset += (coordinates % width) * strides[other];
                    coordinates /= width;
                }
            }
            for (std::size_t j = 0; j < length; ++j)
            {
                line[j] = data[offset + j * strides[axis]];
            }
            if (axes[axis].Execute(line, scratch.subspan(length), direction, execution) == false)
            {
                return false;
            }
            for (std::size_t j = 0; j < length; ++j)
            {
                data[offset + j * strides[axis]] = line[j];
            }
        }
    }
    return true;
}

template<std::floating_point T>
std::optional<StftResult<T>> Stft(std::span<const T> signal, const FftPlan<T>& plan,
    std::size_t hopSize, StftWindow window, FftExecution execution)
{
    const auto length = plan.GetSize();
    if (length == 0 || hopSize == 0)
    {
        return std::nullopt;
    }
    const std::size_t frames = signal.size() < length ? 0 : 1 + (signal.size() - length) / hopSize;
    const std::size_t bins = length / 2 + 1;
    StftResult<T> result{frames, bins, {}};
    if (frames > result.m_Bins.max_size() / bins)
    {
        return std::nullopt;
    }
    if (frames == 0)
    {
        return result;
    }
    result.m_Bins.resize(frames * bins);
    std::vector<T> weights(length, T{1});
    if (window != StftWindow::Rectangular && length > 1)
    {
        const T a = window == StftWindow::Hann ? T{0.5} : T(0.54);
        for (std::size_t i = 0; i < length; ++i)
        {
            const T angle = TwoPiV<T> * (static_cast<T>(i) / static_cast<T>(length - 1));
            weights[i] = a - (T{1} - a) * std::cos(angle);
        }
    }
    std::vector<T> frame(length);
    std::vector<std::complex<T>> scratch(length + plan.GetScratchSize());
    for (std::size_t i = 0; i < frames; ++i)
    {
        for (std::size_t j = 0; j < length; ++j)
        {
            frame[j] = signal[i * hopSize + j] * weights[j];
        }
        if (plan.ExecuteReal(frame, std::span{result.m_Bins}.subspan(i * bins, bins), scratch, execution) == false)
        {
            return std::nullopt;
        }
    }
    return result;
}
}
