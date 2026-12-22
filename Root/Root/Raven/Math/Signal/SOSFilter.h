#pragma once
#include "Raven/Math/Signal/IIRDesign.h"
namespace Raven::math::signal
{
template <std::floating_point T> class InterleavedSignalProcessor;
template <std::floating_point T> class SOSFilter
{
  public:
    [[nodiscard]] SignalStatus Prepare(std::span<const BiquadCoefficients<T>> sections);
    [[nodiscard]] SignalResult<T> Process(T input);
    [[nodiscard]] SignalProcessResult Process(std::span<const T> input, std::span<T> output);
    void Reset();
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    friend class InterleavedSignalProcessor<T>;
    struct State
    {
        T m_First = 0;
        T m_Second = 0;
    };
    [[nodiscard]] SignalResult<T> Preview(T input);
    void Commit(T input);
    std::vector<BiquadCoefficients<T>> m_Sections;
    std::vector<State> m_State;
    std::vector<State> m_Candidate;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/SOSFilter.inl"
