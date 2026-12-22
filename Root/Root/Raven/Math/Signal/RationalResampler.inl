#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalResult<RationalResamplerPlan<T>> RationalResamplerPlan<T>::Create(const RationalResamplerConfig& config)
{
    if (config.m_InputRate == 0 || config.m_OutputRate == 0 || config.m_HalfWidth < 8 || config.m_HalfWidth > 128)
    {
        return {};
    }
    const auto divisor = std::gcd(config.m_InputRate, config.m_OutputRate);
    RationalResamplerPlan plan;
    plan.m_L = config.m_OutputRate / divisor;
    plan.m_M = config.m_InputRate / divisor;
    if (plan.m_L > 1024 || plan.m_M > 1024)
    {
        return {};
    }
    if (plan.m_L == plan.m_M)
    {
        plan.m_Table.push_back(1);
        return {SignalStatus::Success, std::move(plan)};
    }
    plan.m_Radius = config.m_HalfWidth;
    const auto count = 2 * plan.m_Radius + 1;
    plan.m_Table.resize(plan.m_L * count);
    const double cutoff = .45 * std::min(1., static_cast<double>(plan.m_L) / plan.m_M);
    std::vector<double> weights(count);
    for (std::size_t phase = 0; phase < plan.m_L; ++phase)
    {
        double sum = 0;
        const double fraction = static_cast<double>(phase) / plan.m_L;
        for (std::size_t i = 0; i < count; ++i)
        {
            const double k = static_cast<double>(i) - plan.m_Radius;
            weights[i] = 2 * cutoff * detail::Sinc(2 * cutoff * (k - fraction)) *
                         detail::Window(FIRWindow::Blackman, k / plan.m_Radius);
            sum += weights[i];
        }
        if (std::isfinite(sum) == false || std::abs(sum) < 1e-14)
        {
            return {SignalStatus::NumericalFailure};
        }
        double normalized = 0;
        for (std::size_t i = 0; i < count; ++i)
        {
            const T value = static_cast<T>(weights[i] / sum);
            plan.m_Table[phase * count + i] = value;
            normalized += value;
        }
        if (std::isfinite(normalized) == false || std::abs(normalized - 1) > (std::same_as<T, float> ? 2e-5 : 1e-10))
        {
            return {SignalStatus::NumericalFailure};
        }
    }
    return {SignalStatus::Success, std::move(plan)};
}
template <std::floating_point T>
SignalResult<std::size_t> RationalResamplerPlan<T>::GetOutputCount(std::size_t inputCount) const
{
    if (IsValid() == false || inputCount > std::numeric_limits<std::size_t>::max() / m_L)
    {
        return {};
    }
    const auto product = inputCount * m_L;
    return {SignalStatus::Success, product / m_M + (product % m_M != 0 ? 1 : 0)};
}
template <std::floating_point T>
SignalResult<ResamplePosition> RationalResamplerPlan<T>::GetPosition(std::size_t outputIndex) const
{
    if (IsValid() == false || outputIndex > std::numeric_limits<std::size_t>::max() / m_M)
    {
        return {};
    }
    const auto numerator = outputIndex * m_M;
    return {SignalStatus::Success, {numerator / m_L, numerator % m_L}};
}
template <std::floating_point T> std::span<const T> RationalResamplerPlan<T>::GetPhase(std::size_t phase) const
{
    if (phase >= m_L || IsValid() == false)
    {
        return {};
    }
    const auto count = 2 * m_Radius + 1;
    return std::span<const T>(m_Table).subspan(phase * count, count);
}
template <std::floating_point T> std::size_t RationalResamplerPlan<T>::GetLookahead() const
{
    return m_Radius;
}
template <std::floating_point T> std::size_t RationalResamplerPlan<T>::GetL() const
{
    return m_L;
}
template <std::floating_point T> std::size_t RationalResamplerPlan<T>::GetM() const
{
    return m_M;
}
template <std::floating_point T> std::size_t RationalResamplerPlan<T>::GetStorageBytes() const
{
    return m_Table.capacity() * sizeof(T);
}
template <std::floating_point T> bool RationalResamplerPlan<T>::IsValid() const
{
    return m_L != 0 && m_M != 0 && m_Table.size() == m_L * (2 * m_Radius + 1);
}

template <std::floating_point T>
SignalProcessResult ResampleOffline(const RationalResamplerPlan<T>& plan, std::span<const T> input, std::span<T> output)
{
    const auto count = plan.GetOutputCount(input.size());
    if (count.m_Status != SignalStatus::Success || detail::Overlaps(input, output) || detail::IsFinite(input) == false)
    {
        return {};
    }
    if (output.size() < count.m_Value)
    {
        return {SignalStatus::InsufficientOutput};
    }
    if (plan.GetL() == plan.GetM())
    {
        std::copy(input.begin(), input.end(), output.begin());
        return {SignalStatus::Success, input.size(), input.size()};
    }
    const auto radius = plan.GetLookahead();
    for (std::size_t j = 0; j < count.m_Value; ++j)
    {
        const auto position = plan.GetPosition(j).m_Value;
        const auto taps = plan.GetPhase(position.m_Phase);
        T value = 0;
        for (std::size_t i = 0; i < taps.size(); ++i)
        {
            if (i < radius && position.m_Center < radius - i)
            {
                continue;
            }
            if (i >= radius && i - radius >= input.size() - position.m_Center)
            {
                continue;
            }
            const auto index = i < radius ? position.m_Center - (radius - i) : position.m_Center + (i - radius);
            value += taps[i] * input[index];
        }
        if (std::isfinite(value) == false)
        {
            // offline は入力全体を一度参照するため、消費数は成功時だけ入力長を返します。
            return {SignalStatus::NumericalFailure, 0, j};
        }
        output[j] = value;
    }
    return {SignalStatus::Success, input.size(), count.m_Value};
}
} // namespace Raven::math::signal
