#pragma once
#include "Raven/Math/Signal/FFTConvolution.h"
namespace Raven::math::signal
{
enum class FFTConvolutionMode
{
    OverlapAdd,
    OverlapSave,
    Partitioned
};
template <std::floating_point T> class StreamingFFTConvolution
{
  public:
    [[nodiscard]] SignalStatus Prepare(std::span<const T> kernel, std::size_t block, FFTConvolutionMode mode);
    [[nodiscard]] SignalProcessResult Write(std::span<const T> input, std::span<T> output);
    [[nodiscard]] SignalStatus Finish();
    [[nodiscard]] SignalProcessResult Drain(std::span<T> output);
    void Reset();
    [[nodiscard]] std::size_t GetBlockSize() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    [[nodiscard]] bool ProcessBlock();
    [[nodiscard]] SignalProcessResult Pump(std::span<const T> input, std::span<T> output);
    std::optional<FftPlan<T>> m_Plan;
    FFTConvolutionMode m_Mode = FFTConvolutionMode::Partitioned;
    std::vector<std::complex<T>> m_Kernel;
    std::vector<std::complex<T>> m_History;
    std::vector<std::complex<T>> m_Scratch;
    std::vector<std::complex<T>> m_Spectrum;
    std::vector<std::complex<T>> m_NewSpectrum;
    std::vector<T> m_Time;
    std::vector<T> m_Input;
    std::vector<T> m_Overlap;
    std::vector<T> m_NewOverlap;
    std::vector<T> m_Pending;
    std::size_t m_Block = 0;
    std::size_t m_KernelSize = 0;
    std::size_t m_Partitions = 0;
    std::size_t m_Head = 0;
    std::size_t m_Filled = 0;
    std::size_t m_PendingBegin = 0;
    std::size_t m_PendingEnd = 0;
    std::size_t m_Received = 0;
    std::size_t m_Produced = 0;
    bool m_IsFinished = false;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/PartitionedConvolution.inl"
