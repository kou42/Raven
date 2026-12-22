#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus StreamingResampler<T>::Prepare(const RationalResamplerPlan<T>& plan, std::size_t channels)
{
    if (plan.IsValid() == false || channels == 0 || channels > 8)
    {
        return SignalStatus::InvalidInput;
    }
    auto prepared = plan;
    std::vector<T> ring((2 * plan.GetLookahead() + 1) * channels);
    m_Plan = std::move(prepared);
    m_Ring = std::move(ring);
    m_Channels = channels;
    Reset();
    return SignalStatus::Success;
}
template <std::floating_point T>
SignalProcessResult StreamingResampler<T>::Write(std::span<const T> input, std::span<T> output)
{
    if (m_Channels == 0 || m_IsFinished)
    {
        return {SignalStatus::InvalidState};
    }
    if (input.size() % m_Channels != 0 || output.size() % m_Channels != 0 || input.size() / m_Channels > 4096 ||
        detail::Overlaps(input, output) || detail::IsFinite(input) == false ||
        CanAcceptFrames(input.size() / m_Channels) == false)
    {
        return {};
    }
    return Pump(input, output);
}
template <std::floating_point T>
SignalProcessResult StreamingResampler<T>::Pump(std::span<const T> input, std::span<T> output)
{
    const auto radius = m_Plan.GetLookahead();
    const auto capacity = GetHistoryCapacity();
    const auto inputFrames = input.size() / m_Channels;
    const auto outputFrames = output.size() / m_Channels;
    SignalProcessResult result{SignalStatus::Success};
    for (;;)
    {
        const auto count = m_Plan.GetOutputCount(m_Received).m_Value;
        const auto position = m_Plan.GetPosition(m_Produced);
        const bool canProduce = m_Produced < count && position.m_Status == SignalStatus::Success &&
                                (m_IsFinished || (position.m_Value.m_Center < m_Received &&
                                                  radius < m_Received - position.m_Value.m_Center));
        if (canProduce)
        {
            if (result.m_ProducedFrames == outputFrames)
            {
                result.m_Status = SignalStatus::NeedOutput;
                return result;
            }
            const auto center = position.m_Value.m_Center;
            const auto taps = m_Plan.GetPhase(position.m_Value.m_Phase);
            std::array<T, 8> values{};
            if (radius == 0)
            {
                std::copy_n(m_Ring.begin(), m_Channels, output.begin() + result.m_ProducedFrames * m_Channels);
                ++m_Produced;
                ++result.m_ProducedFrames;
                continue;
            }
            for (std::size_t i = 0; i < taps.size(); ++i)
            {
                if ((i < radius && center < radius - i) || (i >= radius && i - radius >= m_Received - center))
                {
                    continue;
                }
                const auto index = i < radius ? center - (radius - i) : center + (i - radius);
                if (m_Received - index > capacity)
                {
                    result.m_Status = SignalStatus::InvalidState;
                    return result;
                }
                const auto offset = (index % capacity) * m_Channels;
                for (std::size_t channel = 0; channel < m_Channels; ++channel)
                {
                    values[channel] += taps[i] * m_Ring[offset + channel];
                }
            }
            if (detail::IsFinite<T>(std::span<const T>(values).first(m_Channels)) == false)
            {
                result.m_Status = SignalStatus::NumericalFailure;
                return result;
            }
            std::copy_n(values.begin(), m_Channels, output.begin() + result.m_ProducedFrames * m_Channels);
            ++m_Produced;
            ++result.m_ProducedFrames;
        }
        else if (result.m_ConsumedFrames < inputFrames)
        {
            // 生成可能な frame を先に処理することで、未生成の出力が参照する履歴の上書きを防ぎます。
            const auto offset = (m_Received % capacity) * m_Channels;
            std::copy_n(input.begin() + result.m_ConsumedFrames * m_Channels, m_Channels, m_Ring.begin() + offset);
            ++m_Received;
            ++result.m_ConsumedFrames;
        }
        else
        {
            result.m_Status = m_IsFinished ? SignalStatus::Completed : SignalStatus::Success;
            return result;
        }
    }
}
template <std::floating_point T> SignalStatus StreamingResampler<T>::Finish()
{
    if (m_Channels == 0)
    {
        return SignalStatus::InvalidState;
    }
    m_IsFinished = true;
    return SignalStatus::Success;
}
template <std::floating_point T> SignalProcessResult StreamingResampler<T>::Drain(std::span<T> output)
{
    if (m_Channels == 0 || m_IsFinished == false)
    {
        return {SignalStatus::InvalidState};
    }
    if (output.size() % m_Channels != 0)
    {
        return {};
    }
    return Pump({}, output);
}
template <std::floating_point T> void StreamingResampler<T>::Reset()
{
    m_Received = 0;
    m_Produced = 0;
    m_IsFinished = false;
    std::fill(m_Ring.begin(), m_Ring.end(), T(0));
}
template <std::floating_point T> std::size_t StreamingResampler<T>::GetLookahead() const
{
    return m_Plan.GetLookahead();
}
template <std::floating_point T> std::size_t StreamingResampler<T>::GetStorageBytes() const
{
    return m_Plan.GetStorageBytes() + m_Ring.capacity() * sizeof(T);
}
template <std::floating_point T> std::size_t StreamingResampler<T>::GetHistoryCapacity() const
{
    return m_Channels == 0 ? 0 : m_Ring.size() / m_Channels;
}
template <std::floating_point T> std::size_t StreamingResampler<T>::GetReceivedFrames() const
{
    return m_Received;
}
template <std::floating_point T> std::size_t StreamingResampler<T>::GetProducedFrames() const
{
    return m_Produced;
}
template <std::floating_point T> bool StreamingResampler<T>::CanAcceptFrames(std::size_t frames) const
{
    return m_Channels != 0 && m_IsFinished == false && frames <= std::numeric_limits<std::size_t>::max() - m_Received &&
           m_Plan.GetOutputCount(m_Received + frames).m_Status == SignalStatus::Success;
}
} // namespace Raven::math::signal
