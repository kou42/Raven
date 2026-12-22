#pragma once
#include "Raven/Math/Signal/RationalResampler.h"
#include <cstdint>
namespace Raven::math::signal
{
template <std::floating_point T> class VariableRateResampler
{
  public:
    [[nodiscard]] SignalStatus Prepare(std::size_t inputFrames, std::span<const double> ratios,
                                       std::size_t radius = 64);
    [[nodiscard]] SignalProcessResult Write(std::span<const T> input, std::span<T> output);
    [[nodiscard]] SignalStatus Finish();
    [[nodiscard]] SignalProcessResult Drain(std::span<T> output);
    void Reset();
    [[nodiscard]] std::span<const std::uint64_t> GetPositions() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    [[nodiscard]] SignalProcessResult Pump(std::span<const T> input, std::span<T> output);
    std::vector<std::uint64_t> m_Positions;
    std::vector<T> m_Table;
    std::vector<T> m_History;
    std::size_t m_InputFrames = 0;
    std::size_t m_Radius = 0;
    std::size_t m_Received = 0;
    std::size_t m_Produced = 0;
    bool m_IsFinished = false;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/VariableRateResampler.inl"
