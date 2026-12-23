#pragma once
#include "Raven/Math/Signal/RationalResampler.h"
namespace Raven::math::signal
{
template <std::floating_point T> class LanczosResamplerPlan
{
  public:
    [[nodiscard]] static SignalResult<LanczosResamplerPlan> Create(const RationalResamplerConfig& config,
                                                                   std::size_t lobes);
    [[nodiscard]] SignalProcessResult Process(std::span<const T> input, std::span<T> output) const;
    [[nodiscard]] SignalResult<std::size_t> GetOutputCount(std::size_t input) const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    RationalResamplerPlan<T> m_Timing;
    std::vector<T> m_Table;
    std::size_t m_Radius = 0;
};
template <std::floating_point T>
[[nodiscard]] SignalProcessResult ResampleLanczos(const RationalResamplerConfig& config, std::size_t lobes,
                                                  std::span<const T> input, std::span<T> output);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/LanczosResampler.inl"
