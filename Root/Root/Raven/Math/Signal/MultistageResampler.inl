#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus MultistageResampler<T>::Prepare(std::span<const RationalResamplerConfig> stages, std::size_t frames)
{
    if (stages.empty() || stages.size() > 4 || frames > 1u << 24)
    {
        return SignalStatus::InvalidInput;
    }
    std::vector<RationalResamplerPlan<T>> plans;
    std::vector<std::size_t> lengths{frames};
    double lookahead = 0;
    std::size_t maximum = 0;
    for (std::size_t i = 0; i < stages.size(); ++i)
    {
        if (i > 0 && stages[i].m_InputRate != stages[i - 1].m_OutputRate)
        {
            return SignalStatus::InvalidInput;
        }
        auto plan = RationalResamplerPlan<T>::Create(stages[i]);
        if (plan.m_Status != SignalStatus::Success)
        {
            return plan.m_Status;
        }
        const auto count = plan.m_Value.GetOutputCount(lengths.back());
        if (count.m_Status != SignalStatus::Success || count.m_Value > 1u << 24)
        {
            return SignalStatus::InvalidInput;
        }
        lengths.push_back(count.m_Value);
        maximum = std::max(maximum, count.m_Value);
        lookahead += static_cast<double>(plan.m_Value.GetLookahead()) / stages[i].m_InputRate;
        plans.push_back(std::move(plan.m_Value));
    }
    const auto gcd = std::gcd(stages.front().m_InputRate, stages.back().m_OutputRate);
    const auto l = stages.back().m_OutputRate / gcd;
    const auto m = stages.front().m_InputRate / gcd;
    if (frames > std::numeric_limits<std::size_t>::max() / l)
    {
        return SignalStatus::InvalidInput;
    }
    const auto product = frames * l;
    std::vector<T> first(maximum), second(maximum);
    m_Count = product / m + (product % m != 0);
    m_Plans = std::move(plans);
    m_Lengths = std::move(lengths);
    m_First = std::move(first);
    m_Second = std::move(second);
    m_Lookahead = lookahead;
    return SignalStatus::Success;
}
template <std::floating_point T>
SignalProcessResult MultistageResampler<T>::Process(std::span<const T> input, std::span<T> output)
{
    if (m_Plans.empty() || input.size() != m_Lengths.front() || detail::IsFinite(input) == false ||
        detail::Overlaps(input, output))
    {
        return {};
    }
    if (output.size() < m_Count)
    {
        return {SignalStatus::InsufficientOutput};
    }
    auto source = input;
    for (std::size_t i = 0; i < m_Plans.size(); ++i)
    {
        auto target = std::span<T>(i % 2 == 0 ? m_First : m_Second).first(m_Lengths[i + 1]);
        const auto result = ResampleOffline<T>(m_Plans[i], source, target);
        if (result.m_Status != SignalStatus::Success)
        {
            return {result.m_Status};
        }
        source = target;
    }
    std::copy_n(source.begin(), m_Count, output.begin());
    return {SignalStatus::Success, input.size(), m_Count};
}
template <std::floating_point T> std::size_t MultistageResampler<T>::GetOutputCount() const
{
    return m_Count;
}
template <std::floating_point T> double MultistageResampler<T>::GetLookaheadSeconds() const
{
    return m_Lookahead;
}
template <std::floating_point T> std::size_t MultistageResampler<T>::GetStorageBytes() const
{
    std::size_t bytes = (m_First.capacity() + m_Second.capacity()) * sizeof(T);
    for (const auto& p : m_Plans)
    {
        bytes += p.GetStorageBytes();
    }
    return bytes;
}
} // namespace Raven::math::signal
