#pragma once
namespace Raven::math::signal::detail
{
template <std::floating_point T> bool IsFinite(std::span<const T> values)
{
    return std::all_of(values.begin(), values.end(), [](T value) { return std::isfinite(value); });
}
template <std::floating_point T> bool Overlaps(std::span<const T> input, std::span<T> output)
{
    if (input.empty() || output.empty())
    {
        return false;
    }
    std::less<const T*> less;
    return less(input.data(), output.data() + output.size()) && less(output.data(), input.data() + input.size());
}
template <std::floating_point T> SignalStatus ValidateFixedBlock(std::span<const T> input, std::span<T> output)
{
    if (output.size() < input.size())
    {
        return SignalStatus::InsufficientOutput;
    }
    if ((Overlaps(input, output) && (input.data() != output.data() || input.size() != output.size())) ||
        IsFinite(input) == false)
    {
        return SignalStatus::InvalidInput;
    }
    return SignalStatus::Success;
}
} // namespace Raven::math::signal::detail
