#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus VariableRateResampler<T>::Prepare(std::size_t frames, std::span<const double> ratios, std::size_t radius)
{
    if (frames > 1u << 24 || ratios.empty() || ratios.size() > 1u << 25 || radius < 8 || radius > 128 ||
        std::any_of(ratios.begin(), ratios.end(),
                    [](double r) { return std::isfinite(r) == false || r < .5 || r > 2; }))
    {
        return SignalStatus::InvalidInput;
    }
    std::vector<std::uint64_t> positions;
    std::uint64_t time = 0;
    const std::uint64_t end = static_cast<std::uint64_t>(frames) << 32;
    for (std::size_t j = 0; time < end; ++j)
    {
        if (j >= ratios.size())
        {
            return SignalStatus::InvalidInput;
        }
        positions.push_back(time);
        const auto step = static_cast<std::uint64_t>(std::llround(4294967296. / ratios[j]));
        if (step > std::numeric_limits<std::uint64_t>::max() - time)
        {
            return SignalStatus::InvalidInput;
        }
        time += step;
    }
    const double cutoff = .45 * std::min(1., *std::min_element(ratios.begin(), ratios.end()));
    const auto width = 2 * radius + 1;
    std::vector<T> table(1025 * width);
    for (std::size_t phase = 0; phase <= 1024; ++phase)
    {
        double sum = 0;
        for (std::size_t i = 0; i < width; ++i)
        {
            const double k = static_cast<double>(i) - radius;
            const double value = 2 * cutoff * detail::Sinc(2 * cutoff * (k - static_cast<double>(phase) / 1024)) *
                                 detail::Window(FIRWindow::Blackman, k / radius);
            table[phase * width + i] = static_cast<T>(value);
            sum += value;
        }
        for (std::size_t i = 0; i < width; ++i)
        {
            table[phase * width + i] = static_cast<T>(table[phase * width + i] / sum);
        }
    }
    std::vector<T> history(width);
    m_Positions = std::move(positions);
    m_Table = std::move(table);
    m_History = std::move(history);
    m_InputFrames = frames;
    m_Radius = radius;
    Reset();
    return SignalStatus::Success;
}
template <std::floating_point T>
SignalProcessResult VariableRateResampler<T>::Write(std::span<const T> input, std::span<T> output)
{
    if (m_History.empty() || m_IsFinished)
    {
        return {SignalStatus::InvalidState};
    }
    if (input.size() > 4096 || input.size() > m_InputFrames - m_Received || detail::Overlaps(input, output) ||
        detail::IsFinite(input) == false)
    {
        return {};
    }
    return Pump(input, output);
}
template <std::floating_point T>
SignalProcessResult VariableRateResampler<T>::Pump(std::span<const T> input, std::span<T> output)
{
    SignalProcessResult result{SignalStatus::Success};
    const auto width = m_History.size();
    for (;;)
    {
        const auto center =
            m_Produced < m_Positions.size() ? static_cast<std::size_t>(m_Positions[m_Produced] >> 32) : m_InputFrames;
        if (m_Produced < m_Positions.size() &&
            (m_IsFinished || (center < m_Received && m_Radius < m_Received - center)))
        {
            if (result.m_ProducedFrames == output.size())
            {
                result.m_Status = SignalStatus::NeedOutput;
                return result;
            }
            const auto fraction = static_cast<std::uint32_t>(m_Positions[m_Produced]);
            const auto phase = fraction >> 22;
            const double blend = (fraction & 0x3fffffu) / 4194304.;
            T value = 0;
            for (std::size_t i = 0; i < width; ++i)
            {
                if ((i < m_Radius && center < m_Radius - i) || (i >= m_Radius && i - m_Radius >= m_Received - center))
                {
                    continue;
                }
                const auto index = i < m_Radius ? center - (m_Radius - i) : center + (i - m_Radius);
                if (m_Received - index > width)
                {
                    result.m_Status = SignalStatus::InvalidState;
                    return result;
                }
                const T coefficient =
                    std::lerp(m_Table[phase * width + i], m_Table[(phase + 1) * width + i], static_cast<T>(blend));
                value += coefficient * m_History[index % width];
            }
            if (std::isfinite(value) == false)
            {
                result.m_Status = SignalStatus::NumericalFailure;
                return result;
            }
            output[result.m_ProducedFrames++] = value;
            ++m_Produced;
        }
        else if (result.m_ConsumedFrames < input.size())
        {
            m_History[m_Received % width] = input[result.m_ConsumedFrames++];
            ++m_Received;
        }
        else
        {
            result.m_Status = m_IsFinished ? SignalStatus::Completed : SignalStatus::Success;
            return result;
        }
    }
}
template <std::floating_point T> SignalStatus VariableRateResampler<T>::Finish()
{
    if (m_History.empty() || m_Received != m_InputFrames)
    {
        return SignalStatus::InvalidState;
    }
    m_IsFinished = true;
    return SignalStatus::Success;
}
template <std::floating_point T> SignalProcessResult VariableRateResampler<T>::Drain(std::span<T> output)
{
    return m_IsFinished ? Pump({}, output) : SignalProcessResult{SignalStatus::InvalidState};
}
template <std::floating_point T> void VariableRateResampler<T>::Reset()
{
    m_Received = 0;
    m_Produced = 0;
    m_IsFinished = false;
    std::fill(m_History.begin(), m_History.end(), T(0));
}
template <std::floating_point T> std::span<const std::uint64_t> VariableRateResampler<T>::GetPositions() const
{
    return m_Positions;
}
template <std::floating_point T> std::size_t VariableRateResampler<T>::GetStorageBytes() const
{
    return m_Positions.capacity() * sizeof(std::uint64_t) + (m_Table.capacity() + m_History.capacity()) * sizeof(T);
}
} // namespace Raven::math::signal
