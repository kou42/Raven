#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalResult<LanczosResamplerPlan<T>> LanczosResamplerPlan<T>::Create(const RationalResamplerConfig& config,
                                                                      std::size_t lobes)
{
    if (lobes != 8 && lobes != 16 && lobes != 32)
    {
        return {};
    }
    auto prepared = RationalResamplerPlan<T>::Create(config);
    if (prepared.m_Status != SignalStatus::Success)
    {
        return {prepared.m_Status};
    }
    LanczosResamplerPlan result;
    result.m_Timing = std::move(prepared.m_Value);
    if (result.m_Timing.GetL() == result.m_Timing.GetM())
    {
        return {SignalStatus::Success, std::move(result)};
    }
    const double c = std::min(1., static_cast<double>(result.m_Timing.GetL()) / result.m_Timing.GetM());
    result.m_Radius = static_cast<std::size_t>(std::ceil(lobes / c));
    if (result.m_Radius > 256)
    {
        return {};
    }
    const auto width = 2 * result.m_Radius + 1;
    result.m_Table.resize(result.m_Timing.GetL() * width);
    for (std::size_t phase = 0; phase < result.m_Timing.GetL(); ++phase)
    {
        const double q = static_cast<double>(phase) / result.m_Timing.GetL();
        double sum = 0;
        for (std::size_t i = 0; i < width; ++i)
        {
            const double x = static_cast<double>(i) - result.m_Radius - q;
            const double value =
                std::abs(x) >= result.m_Radius ? 0 : c * detail::Sinc(c * x) * detail::Sinc(x / result.m_Radius);
            result.m_Table[phase * width + i] = static_cast<T>(value);
            sum += value;
        }
        if (std::abs(sum) < 1e-14 || !std::isfinite(sum))
        {
            return {SignalStatus::NumericalFailure};
        }
        for (std::size_t i = 0; i < width; ++i)
        {
            result.m_Table[phase * width + i] = static_cast<T>(result.m_Table[phase * width + i] / sum);
        }
    }
    return {SignalStatus::Success, std::move(result)};
}
template <std::floating_point T>
SignalProcessResult LanczosResamplerPlan<T>::Process(std::span<const T> input, std::span<T> output) const
{
    const auto count = m_Timing.GetOutputCount(input.size());
    if (count.m_Status != SignalStatus::Success || detail::IsFinite(input) == false || detail::Overlaps(input, output))
    {
        return {};
    }
    if (output.size() < count.m_Value)
    {
        return {SignalStatus::InsufficientOutput};
    }
    if (m_Radius == 0)
    {
        std::copy(input.begin(), input.end(), output.begin());
        return {SignalStatus::Success, input.size(), input.size()};
    }
    const auto width = 2 * m_Radius + 1;
    for (std::size_t j = 0; j < count.m_Value; ++j)
    {
        const auto pos = m_Timing.GetPosition(j).m_Value;
        double value = 0;
        for (std::size_t i = 0; i < width; ++i)
        {
            if ((i < m_Radius && pos.m_Center < m_Radius - i) ||
                (i >= m_Radius && i - m_Radius >= input.size() - pos.m_Center))
            {
                continue;
            }
            const auto index = i < m_Radius ? pos.m_Center - (m_Radius - i) : pos.m_Center + (i - m_Radius);
            value += m_Table[pos.m_Phase * width + i] * input[index];
        }
        const T sample = static_cast<T>(value);
        if (std::isfinite(sample) == false)
        {
            return {SignalStatus::NumericalFailure, 0, j};
        }
        output[j] = sample;
    }
    return {SignalStatus::Success, input.size(), count.m_Value};
}
template <std::floating_point T>
SignalResult<std::size_t> LanczosResamplerPlan<T>::GetOutputCount(std::size_t input) const
{
    return m_Timing.GetOutputCount(input);
}
template <std::floating_point T> std::size_t LanczosResamplerPlan<T>::GetStorageBytes() const
{
    return m_Timing.GetStorageBytes() + m_Table.capacity() * sizeof(T);
}
template <std::floating_point T>
SignalProcessResult ResampleLanczos(const RationalResamplerConfig& config, std::size_t lobes, std::span<const T> input,
                                    std::span<T> output)
{
    const auto plan = LanczosResamplerPlan<T>::Create(config, lobes);
    if (plan.m_Status != SignalStatus::Success)
    {
        return {plan.m_Status};
    }
    return plan.m_Value.Process(input, output);
}
} // namespace Raven::math::signal
