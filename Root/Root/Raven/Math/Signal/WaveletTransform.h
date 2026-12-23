#pragma once
#include "Raven/Math/Signal/SignalResult.h"
#include <array>
namespace Raven::math::signal
{
enum class WaveletKind
{
    Haar,
    Daubechies2,
    Daubechies4
};
template <std::floating_point T>
[[nodiscard]] SignalStatus WaveletTransform(std::span<T> data, std::span<T> scratch, WaveletKind kind,
                                            std::size_t levels, bool isInverse = false);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/WaveletTransform.inl"
