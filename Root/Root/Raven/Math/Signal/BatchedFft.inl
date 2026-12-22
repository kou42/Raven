#pragma once
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus ExecuteBatchedFft(const FftPlan<T>& plan, std::span<std::complex<T>> data, std::size_t batches,
                               std::size_t stride, std::span<std::complex<T>> scratch, FftDirection direction,
                               FftExecution execution)
{
    const auto size = plan.GetSize();
    if (size == 0 || batches == 0 || stride < size || data.size() < size ||
        (batches - 1) > (data.size() - size) / stride || scratch.size() < plan.GetScratchSize())
    {
        return SignalStatus::InvalidInput;
    }
    std::less<const std::complex<T>*> less;
    if (!scratch.empty() && less(data.data(), scratch.data() + scratch.size()) &&
        less(scratch.data(), data.data() + data.size()))
    {
        return SignalStatus::InvalidInput;
    }
    for (std::size_t i = 0; i < batches; ++i)
    {
        for (const auto value : data.subspan(i * stride, size))
        {
            if (!std::isfinite(value.real()) || !std::isfinite(value.imag()))
            {
                return SignalStatus::InvalidInput;
            }
        }
    }
    for (std::size_t i = 0; i < batches; ++i)
    {
        if (plan.Execute(data.subspan(i * stride, size), scratch, direction, execution) == false)
        {
            return SignalStatus::NumericalFailure;
        }
    }
    return SignalStatus::Success;
}
} // namespace Raven::math::signal
