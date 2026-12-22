#pragma once
#include "Raven/Math/Signal/FIRFilter.h"
#include "Raven/Math/Signal/SOSFilter.h"
#include <array>
#include <variant>
namespace Raven::math::signal
{
template <std::floating_point T> class SignalProcessingPipeline;
template <std::floating_point T> class InterleavedSignalProcessor
{
  public:
    [[nodiscard]] SignalStatus PrepareFIR(std::span<const T> taps, std::size_t channels);
    [[nodiscard]] SignalStatus PrepareSOS(std::span<const BiquadCoefficients<T>> sections, std::size_t channels);
    [[nodiscard]] SignalProcessResult Process(std::span<const T> input, std::span<T> output);
    void Reset();
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    friend class SignalProcessingPipeline<T>;
    [[nodiscard]] SignalStatus Preview(std::span<const T> input, std::span<T> output);
    void Commit(std::span<const T> input);
    using ChannelFilter = std::variant<FIRFilter<T>, SOSFilter<T>>;
    std::vector<ChannelFilter> m_Filters;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/InterleavedSignalProcessor.inl"
