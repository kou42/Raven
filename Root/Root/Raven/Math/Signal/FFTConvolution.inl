#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalResult<std::vector<T>> FFTConvolve(std::span<const T> input, std::span<const T> kernel, FftExecution execution)
{
    if (detail::IsFinite(input) == false || detail::IsFinite(kernel) == false)
    {
        return {};
    }
    if (input.empty() || kernel.empty())
    {
        return {SignalStatus::Success, {}};
    }
    if (input.size() > 1u << 22 || kernel.size() > 65536 || input.size() + kernel.size() - 1 > 1u << 22)
    {
        return {};
    }
    const auto count = input.size() + kernel.size() - 1;
    const auto size = std::bit_ceil(count);
    const auto plan = FftPlan<T>::Create(size);
    if (!plan)
    {
        return {SignalStatus::NumericalFailure};
    }
    std::vector<T> padded(size), output(size);
    std::vector<std::complex<T>> a(size / 2 + 1), b(size / 2 + 1), scratch(size + plan->GetScratchSize());
    std::copy(input.begin(), input.end(), padded.begin());
    if (plan->ExecuteReal(padded, a, scratch, execution) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    std::fill(padded.begin(), padded.end(), T(0));
    std::copy(kernel.begin(), kernel.end(), padded.begin());
    if (plan->ExecuteReal(padded, b, scratch, execution) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        a[i] *= b[i];
    }
    a.front().imag(0);
    if (size % 2 == 0)
    {
        a.back().imag(0);
    }
    if (plan->ExecuteInverseReal(a, output, scratch, execution) == false)
    {
        return {SignalStatus::NumericalFailure};
    }
    output.resize(count);
    return {SignalStatus::Success, std::move(output)};
}
} // namespace Raven::math::signal
