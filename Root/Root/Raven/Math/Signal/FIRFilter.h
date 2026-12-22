#pragma once
#include "Raven/Math/Signal/FIRDesign.h"
namespace Raven::math::signal
{
template <std::floating_point T> class InterleavedSignalProcessor;
template <std::floating_point T> class FIRFilter
{
  public:
    [[nodiscard]] SignalStatus Prepare(std::span<const T> taps);
    [[nodiscard]] SignalResult<T> Process(T input);
    [[nodiscard]] SignalProcessResult Process(std::span<const T> input, std::span<T> output);
    void Reset();
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    friend class InterleavedSignalProcessor<T>;
    [[nodiscard]] SignalResult<T> Preview(T input) const;
    void Commit(T input);
    std::vector<T> m_Taps;
    std::vector<T> m_History;
    std::size_t m_Next = 0;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/FIRFilter.inl"
