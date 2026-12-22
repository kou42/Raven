#pragma once
namespace Raven::math::signal
{
template <std::floating_point T> SignalStatus FIRFilter<T>::Prepare(std::span<const T> taps)
{
    if (taps.size() < 3 || taps.size() > 4095 || taps.size() % 2 == 0 || detail::IsFinite(taps) == false)
    {
        return SignalStatus::InvalidInput;
    }
    std::vector<T> coefficients(taps.begin(), taps.end());
    std::vector<T> history(taps.size(), T(0));
    m_Taps = std::move(coefficients);
    m_History = std::move(history);
    m_Next = 0;
    return SignalStatus::Success;
}
template <std::floating_point T> SignalResult<T> FIRFilter<T>::Preview(T input) const
{
    if (m_Taps.empty())
    {
        return {SignalStatus::InvalidState};
    }
    if (std::isfinite(input) == false)
    {
        return {};
    }
    T value = m_Taps[0] * input;
    std::size_t index = m_Next;
    for (std::size_t i = 1; i < m_Taps.size(); ++i)
    {
        index = index == 0 ? m_History.size() - 1 : index - 1;
        value += m_Taps[i] * m_History[index];
    }
    if (std::isfinite(value) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    return {SignalStatus::Success, value};
}
template <std::floating_point T> void FIRFilter<T>::Commit(T input)
{
    m_History[m_Next] = input;
    m_Next = (m_Next + 1) % m_History.size();
}
template <std::floating_point T> SignalResult<T> FIRFilter<T>::Process(T input)
{
    const auto result = Preview(input);
    if (result.m_Status == SignalStatus::Success)
    {
        Commit(input);
    }
    return result;
}
template <std::floating_point T>
SignalProcessResult FIRFilter<T>::Process(std::span<const T> input, std::span<T> output)
{
    const auto status = detail::ValidateFixedBlock(input, output);
    if (status != SignalStatus::Success)
    {
        return {status};
    }
    if (m_Taps.empty())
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
template <std::floating_point T> void FIRFilter<T>::Reset()
{
    std::fill(m_History.begin(), m_History.end(), T(0));
    m_Next = 0;
}
template <std::floating_point T> std::size_t FIRFilter<T>::GetStorageBytes() const
{
    return (m_Taps.capacity() + m_History.capacity()) * sizeof(T);
}
} // namespace Raven::math::signal
