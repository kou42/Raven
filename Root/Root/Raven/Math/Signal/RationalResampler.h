#pragma once
#include "Raven/Math/Signal/FIRDesign.h"
#include <numeric>
namespace Raven::math::signal
{
struct RationalResamplerConfig
{
    std::size_t m_InputRate = 48000;
    std::size_t m_OutputRate = 16000;
    std::size_t m_HalfWidth = 64;
};
struct ResamplePosition
{
    std::size_t m_Center = 0;
    std::size_t m_Phase = 0;
};
template <std::floating_point T> class RationalResamplerPlan
{
  public:
    [[nodiscard]] static SignalResult<RationalResamplerPlan> Create(const RationalResamplerConfig& config);
    [[nodiscard]] SignalResult<std::size_t> GetOutputCount(std::size_t inputCount) const;
    [[nodiscard]] SignalResult<ResamplePosition> GetPosition(std::size_t outputIndex) const;
    [[nodiscard]] std::span<const T> GetPhase(std::size_t phase) const;
    [[nodiscard]] std::size_t GetLookahead() const;
    [[nodiscard]] std::size_t GetL() const;
    [[nodiscard]] std::size_t GetM() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;
    [[nodiscard]] bool IsValid() const;

  private:
    std::size_t m_L = 0;
    std::size_t m_M = 0;
    std::size_t m_Radius = 0;
    std::vector<T> m_Table;
};
template <std::floating_point T>
[[nodiscard]] SignalProcessResult ResampleOffline(const RationalResamplerPlan<T>& plan, std::span<const T> input,
                                                  std::span<T> output);
} // namespace Raven::math::signal
#include "Raven/Math/Signal/RationalResampler.inl"
