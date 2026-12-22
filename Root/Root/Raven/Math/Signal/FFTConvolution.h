#pragma once
#include "Raven/Math/Signal/FftPlan.h"
#include "Raven/Math/Signal/SignalResult.h"
#include <bit>
namespace Raven::math::signal
{
template <std::floating_point T>
[[nodiscard]] SignalResult<std::vector<T>> FFTConvolve(std::span<const T> input, std::span<const T> kernel,
                                                       FftExecution execution = FftExecution::Scalar);
}
#include "Raven/Math/Signal/FFTConvolution.inl"
