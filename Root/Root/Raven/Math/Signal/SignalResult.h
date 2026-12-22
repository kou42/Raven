#pragma once
#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <functional>
#include <limits>
#include <span>
#include <vector>

namespace Raven::math::signal
{
enum class SignalStatus
{
    Success,
    InvalidInput,
    InsufficientOutput,
    NumericalFailure,
    InvalidState,
    NeedOutput,
    Completed
};

template <typename TValue> struct SignalResult
{
    SignalStatus m_Status = SignalStatus::InvalidInput;
    TValue m_Value{};
};

struct SignalProcessResult
{
    SignalStatus m_Status = SignalStatus::InvalidInput;
    std::size_t m_ConsumedFrames = 0;
    std::size_t m_ProducedFrames = 0;
};

namespace detail
{
template <std::floating_point T> [[nodiscard]] bool IsFinite(std::span<const T> values);
template <std::floating_point T> [[nodiscard]] bool Overlaps(std::span<const T> input, std::span<T> output);
template <std::floating_point T>
[[nodiscard]] SignalStatus ValidateFixedBlock(std::span<const T> input, std::span<T> output);
} // namespace detail
} // namespace Raven::math::signal
#include "Raven/Math/Signal/SignalResult.inl"
