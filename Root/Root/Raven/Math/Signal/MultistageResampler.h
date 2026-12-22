#pragma once
#include "Raven/Math/Signal/RationalResampler.h"
namespace Raven::math::signal
{
template <std::floating_point T> class MultistageResampler
{
  public:
    [[nodiscard]] SignalStatus Prepare(std::span<const RationalResamplerConfig> stages, std::size_t inputFrames);
    [[nodiscard]] SignalProcessResult Process(std::span<const T> input, std::span<T> output);
    [[nodiscard]] std::size_t GetOutputCount() const;
    [[nodiscard]] double GetLookaheadSeconds() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    std::vector<RationalResamplerPlan<T>> m_Plans;
    std::vector<std::size_t> m_Lengths;
    std::vector<T> m_First;
    std::vector<T> m_Second;
    std::size_t m_Count = 0;
    double m_Lookahead = 0;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/MultistageResampler.inl"
