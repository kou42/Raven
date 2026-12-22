#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus InterleavedSignalProcessor<T>::PrepareFIR(std::span<const T> taps, std::size_t channels)
{
    if (channels == 0 || channels > 8)
    {
        return SignalStatus::InvalidInput;
    }
    FIRFilter<T> filter;
    const auto status = filter.Prepare(taps);
    if (status != SignalStatus::Success)
    {
        return status;
    }
    m_Filters = std::vector<ChannelFilter>(channels, ChannelFilter{filter});
    return SignalStatus::Success;
}
template <std::floating_point T>
SignalStatus InterleavedSignalProcessor<T>::PrepareSOS(std::span<const BiquadCoefficients<T>> sections,
                                                       std::size_t channels)
{
    if (channels == 0 || channels > 8)
    {
        return SignalStatus::InvalidInput;
    }
    SOSFilter<T> filter;
    const auto status = filter.Prepare(sections);
    if (status != SignalStatus::Success)
    {
        return status;
    }
    m_Filters = std::vector<ChannelFilter>(channels, ChannelFilter{filter});
    return SignalStatus::Success;
}
template <std::floating_point T>
SignalStatus InterleavedSignalProcessor<T>::Preview(std::span<const T> input, std::span<T> output)
{
    for (std::size_t channel = 0; channel < m_Filters.size(); ++channel)
    {
        const auto result =
            std::visit([&](auto& filter) { return filter.Preview(input[channel]); }, m_Filters[channel]);
        if (result.m_Status != SignalStatus::Success)
        {
            return result.m_Status;
        }
        output[channel] = result.m_Value;
    }
    return SignalStatus::Success;
}
template <std::floating_point T> void InterleavedSignalProcessor<T>::Commit(std::span<const T> input)
{
    for (std::size_t channel = 0; channel < m_Filters.size(); ++channel)
    {
        std::visit([&](auto& filter) { filter.Commit(input[channel]); }, m_Filters[channel]);
    }
}
template <std::floating_point T>
SignalProcessResult InterleavedSignalProcessor<T>::Process(std::span<const T> input, std::span<T> output)
{
    const auto channels = m_Filters.size();
    if (channels == 0)
    {
        return {SignalStatus::InvalidState};
    }
    if (input.size() % channels != 0 || output.size() % channels != 0 || input.size() / channels > 4096)
    {
        return {};
    }
    const auto status = detail::ValidateFixedBlock(input, output);
    if (status != SignalStatus::Success)
    {
        return {status};
    }
    std::array<T, 8> values{};
    for (std::size_t frame = 0; frame < input.size() / channels; ++frame)
    {
        const auto samples = input.subspan(frame * channels, channels);
        const auto candidate = Preview(samples, values);
        if (candidate != SignalStatus::Success)
        {
            return {candidate, frame, frame};
        }
        // 全 channel が成功した frame だけ state/output を確定します。
        Commit(samples);
        std::copy_n(values.begin(), channels, output.begin() + frame * channels);
    }
    return {SignalStatus::Success, input.size() / channels, input.size() / channels};
}
template <std::floating_point T> void InterleavedSignalProcessor<T>::Reset()
{
    for (auto& filter : m_Filters)
    {
        std::visit([](auto& item) { item.Reset(); }, filter);
    }
}
template <std::floating_point T> std::size_t InterleavedSignalProcessor<T>::GetStorageBytes() const
{
    std::size_t bytes = m_Filters.capacity() * sizeof(ChannelFilter);
    for (const auto& filter : m_Filters)
    {
        bytes += std::visit([](const auto& item) { return item.GetStorageBytes(); }, filter);
    }
    return bytes;
}
} // namespace Raven::math::signal
