#pragma once
#include "Raven/Math/Signal/RationalResampler.h"
#include <array>
namespace Raven::math::signal
{
template <std::floating_point T> class StreamingResampler
{
  public:
    [[nodiscard]] SignalStatus Prepare(const RationalResamplerPlan<T>& plan, std::size_t channels = 1);
    [[nodiscard]] SignalProcessResult Write(std::span<const T> input, std::span<T> output);
    [[nodiscard]] SignalStatus Finish();
    [[nodiscard]] SignalProcessResult Drain(std::span<T> output);
    void Reset();
    [[nodiscard]] std::size_t GetLookahead() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;
    [[nodiscard]] std::size_t GetHistoryCapacity() const;
    [[nodiscard]] std::size_t GetReceivedFrames() const;
    [[nodiscard]] std::size_t GetProducedFrames() const;
    [[nodiscard]] bool CanAcceptFrames(std::size_t frames) const;

  private:
    [[nodiscard]] SignalProcessResult Pump(std::span<const T> input, std::span<T> output);
    RationalResamplerPlan<T> m_Plan;
    std::vector<T> m_Ring;
    std::size_t m_Channels = 0;
    std::size_t m_Received = 0;
    std::size_t m_Produced = 0;
    bool m_IsFinished = false;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/StreamingResampler.inl"
