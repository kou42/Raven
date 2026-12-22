#pragma once
#include "Raven/Math/Signal/FftPlan.h"
#include "Raven/Math/Signal/SignalResult.h"
namespace Raven::math::signal
{
template <std::floating_point T>
[[nodiscard]] SignalStatus ExecuteBatchedFft(const FftPlan<T>& plan, std::span<std::complex<T>> data,
                                             std::size_t batches, std::size_t stride,
                                             std::span<std::complex<T>> scratch,
                                             FftDirection direction = FftDirection::Forward,
                                             FftExecution execution = FftExecution::Scalar);
}
#include "Raven/Math/Signal/BatchedFft.inl"
