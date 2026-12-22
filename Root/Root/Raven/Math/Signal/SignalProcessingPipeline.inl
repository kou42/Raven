#pragma once
namespace Raven::math::signal
{
template <std::floating_point T> void SignalProcessingPipeline<T>::RMSAccumulator::Add(std::span<const T> samples)
{
    for (T sample : samples)
    {
        const double value = std::abs(static_cast<double>(sample));
        if (value > m_Scale)
        {
            const double ratio = m_Scale / value;
            m_SquaredSum = m_SquaredSum * ratio * ratio + 1;
            m_Scale = value;
        }
        else if (m_Scale > 0)
        {
            const double ratio = value / m_Scale;
            m_SquaredSum += ratio * ratio;
        }
    }
}
template <std::floating_point T>
std::optional<double> SignalProcessingPipeline<T>::RMSAccumulator::Get(std::size_t frames, std::size_t channels) const
{
    if (frames == 0 || channels == 0)
    {
        return std::nullopt;
    }
    // 単純な x*x の総和は大振幅入力で overflow するため、最大振幅でスケールします。
    return m_Scale * std::sqrt(std::min(1., m_SquaredSum / (static_cast<double>(frames) * channels)));
}
template <std::floating_point T> SignalStatus SignalProcessingPipeline<T>::Prepare(const SignalPipelineConfig& config)
{
    if (config.m_Channels == 0 || config.m_Channels > 8)
    {
        return SignalStatus::InvalidInput;
    }
    const auto plan = RationalResamplerPlan<T>::Create(config.m_Rate);
    if (plan.m_Status != SignalStatus::Success)
    {
        return plan.m_Status;
    }
    InterleavedSignalProcessor<T> filter;
    std::optional<std::size_t> delay;
    SignalStatus status = SignalStatus::InvalidInput;
    if (config.m_UseIIR)
    {
        if (config.m_IIR.m_SampleRate != static_cast<double>(config.m_Rate.m_InputRate))
        {
            return SignalStatus::InvalidInput;
        }
        const auto design = DesignButterworth<T>(config.m_IIR);
        if (design.m_Status != SignalStatus::Success)
        {
            return design.m_Status;
        }
        status = filter.PrepareSOS(design.m_Value, config.m_Channels);
    }
    else
    {
        if (config.m_FIR.m_SampleRate != static_cast<double>(config.m_Rate.m_InputRate))
        {
            return SignalStatus::InvalidInput;
        }
        const auto design = DesignFIR<T>(config.m_FIR);
        if (design.m_Status != SignalStatus::Success)
        {
            return design.m_Status;
        }
        status = filter.PrepareFIR(design.m_Value.m_Taps, config.m_Channels);
        delay = design.m_Value.m_GroupDelaySamples;
    }
    if (status != SignalStatus::Success)
    {
        return status;
    }
    StreamingResampler<T> resampler;
    status = resampler.Prepare(plan.m_Value, config.m_Channels);
    if (status != SignalStatus::Success)
    {
        return status;
    }
    m_Filter = std::move(filter);
    m_Resampler = std::move(resampler);
    m_Channels = config.m_Channels;
    m_FilterDelay = delay;
    m_IsFinished = false;
    m_InputRMS = {};
    m_OutputRMS = {};
    return SignalStatus::Success;
}
template <std::floating_point T>
SignalProcessResult SignalProcessingPipeline<T>::Process(std::span<const T> input, std::span<T> output)
{
    if (m_Channels == 0 || m_IsFinished)
    {
        return {SignalStatus::InvalidState};
    }
    if (input.size() % m_Channels != 0 || output.size() % m_Channels != 0 || input.size() / m_Channels > 4096 ||
        detail::Overlaps(input, output) || detail::IsFinite(input) == false ||
        m_Resampler.CanAcceptFrames(input.size() / m_Channels) == false)
    {
        return {};
    }
    SignalProcessResult result{SignalStatus::Success};
    auto pending = m_Resampler.Write({}, output);
    result.m_ProducedFrames = pending.m_ProducedFrames;
    m_OutputRMS.Add(std::span<const T>(output).first(pending.m_ProducedFrames * m_Channels));
    if (pending.m_Status != SignalStatus::Success)
    {
        result.m_Status = pending.m_Status;
        return result;
    }
    std::array<T, 8> candidate{};
    for (std::size_t frame = 0; frame < input.size() / m_Channels; ++frame)
    {
        const auto samples = input.subspan(frame * m_Channels, m_Channels);
        const auto status = m_Filter.Preview(samples, candidate);
        if (status != SignalStatus::Success)
        {
            result.m_Status = status;
            return result;
        }
        const auto step = m_Resampler.Write(std::span<const T>(candidate).first(m_Channels),
                                            output.subspan(result.m_ProducedFrames * m_Channels));
        if (step.m_ConsumedFrames == 1)
        {
            // 下流が実際に受け取った場合だけ上流 state を進めます。
            m_Filter.Commit(samples);
            m_InputRMS.Add(samples);
            ++result.m_ConsumedFrames;
        }
        m_OutputRMS.Add(std::span<const T>(output).subspan(result.m_ProducedFrames * m_Channels,
                                                           step.m_ProducedFrames * m_Channels));
        result.m_ProducedFrames += step.m_ProducedFrames;
        if (step.m_Status != SignalStatus::Success)
        {
            result.m_Status = step.m_Status;
            return result;
        }
    }
    return result;
}
template <std::floating_point T> SignalStatus SignalProcessingPipeline<T>::Finish()
{
    const auto status = m_Resampler.Finish();
    if (status == SignalStatus::Success)
    {
        m_IsFinished = true;
    }
    return status;
}
template <std::floating_point T> SignalProcessResult SignalProcessingPipeline<T>::Drain(std::span<T> output)
{
    const auto result = m_Resampler.Drain(output);
    m_OutputRMS.Add(std::span<const T>(output).first(result.m_ProducedFrames * m_Channels));
    return result;
}
template <std::floating_point T> void SignalProcessingPipeline<T>::Reset()
{
    m_Filter.Reset();
    m_Resampler.Reset();
    m_IsFinished = false;
    m_InputRMS = {};
    m_OutputRMS = {};
}
template <std::floating_point T> SignalPipelineDiagnostics SignalProcessingPipeline<T>::GetDiagnostics() const
{
    SignalPipelineDiagnostics result{m_Resampler.GetReceivedFrames(),
                                     m_Resampler.GetProducedFrames(),
                                     m_FilterDelay,
                                     m_Resampler.GetLookahead(),
                                     m_InputRMS.Get(m_Resampler.GetReceivedFrames(), m_Channels),
                                     m_OutputRMS.Get(m_Resampler.GetProducedFrames(), m_Channels),
                                     std::nullopt};
    if (result.m_InputRMS && *result.m_InputRMS > 0 && result.m_OutputRMS)
    {
        const double gain = *result.m_OutputRMS / *result.m_InputRMS;
        if (std::isfinite(gain))
        {
            result.m_RMSGain = gain;
        }
    }
    return result;
}
template <std::floating_point T> std::size_t SignalProcessingPipeline<T>::GetStorageBytes() const
{
    return m_Filter.GetStorageBytes() + m_Resampler.GetStorageBytes();
}
} // namespace Raven::math::signal
