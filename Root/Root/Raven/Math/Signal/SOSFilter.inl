#pragma once
namespace Raven::math::signal
{
template <std::floating_point T> SignalStatus SOSFilter<T>::Prepare(std::span<const BiquadCoefficients<T>> sections)
{
    if (sections.empty() || sections.size() > 32 ||
        std::all_of(sections.begin(), sections.end(), [](const auto& section) { return IsStableBiquad(section); }) ==
            false)
    {
        return SignalStatus::InvalidInput;
    }
    std::vector<BiquadCoefficients<T>> coefficients(sections.begin(), sections.end());
    std::vector<State> state(sections.size());
    std::vector<State> candidate(sections.size());
    m_Sections = std::move(coefficients);
    m_State = std::move(state);
    m_Candidate = std::move(candidate);
    return SignalStatus::Success;
}
template <std::floating_point T> SignalResult<T> SOSFilter<T>::Preview(T input)
{
    if (m_Sections.empty())
    {
        return {SignalStatus::InvalidState};
    }
    if (std::isfinite(input) == false)
    {
        return {};
    }
    for (std::size_t i = 0; i < m_Sections.size(); ++i)
    {
        const auto& c = m_Sections[i];
        const auto& state = m_State[i];
        const T y = c.m_B0 * input + state.m_First;
        const T first = c.m_B1 * input - c.m_A1 * y + state.m_Second;
        const T second = c.m_B2 * input - c.m_A2 * y;
        if (std::isfinite(y) == false || std::isfinite(first) == false || std::isfinite(second) == false)
        {
            return {SignalStatus::NumericalFailure};
        }
        m_Candidate[i] = {first, second};
        input = y;
    }
    return {SignalStatus::Success, input};
}
template <std::floating_point T> void SOSFilter<T>::Commit(T)
{
    // 途中の section が失敗しても旧 state を保持できるよう、成功後だけ交換します。
    m_State.swap(m_Candidate);
}
template <std::floating_point T> SignalResult<T> SOSFilter<T>::Process(T input)
{
    const auto result = Preview(input);
    if (result.m_Status == SignalStatus::Success)
    {
        Commit(input);
    }
    return result;
}
template <std::floating_point T>
SignalProcessResult SOSFilter<T>::Process(std::span<const T> input, std::span<T> output)
{
    const auto status = detail::ValidateFixedBlock(input, output);
    if (status != SignalStatus::Success)
    {
        return {status};
    }
    if (m_Sections.empty())
    {
        return {SignalStatus::InvalidState};
    }
    for (std::size_t i = 0; i < input.size(); ++i)
    {
        const auto result = Process(input[i]);
        if (result.m_Status != SignalStatus::Success)
        {
            return {result.m_Status, i, i};
        }
        output[i] = result.m_Value;
    }
    return {SignalStatus::Success, input.size(), input.size()};
}
template <std::floating_point T> void SOSFilter<T>::Reset()
{
    std::fill(m_State.begin(), m_State.end(), State{});
    std::fill(m_Candidate.begin(), m_Candidate.end(), State{});
}
template <std::floating_point T> std::size_t SOSFilter<T>::GetStorageBytes() const
{
    return m_Sections.capacity() * sizeof(BiquadCoefficients<T>) +
           (m_State.capacity() + m_Candidate.capacity()) * sizeof(State);
}
} // namespace Raven::math::signal
