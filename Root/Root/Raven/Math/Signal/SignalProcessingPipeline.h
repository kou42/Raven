#pragma once
#include "Raven/Math/Signal/InterleavedSignalProcessor.h"
#include "Raven/Math/Signal/StreamingResampler.h"
#include <optional>
namespace Raven::math::signal
{
struct SignalPipelineConfig
{
    RationalResamplerConfig m_Rate;
    FIRDesignConfig m_FIR;
    ButterworthConfig m_IIR;
    std::size_t m_Channels = 2;
    bool m_UseIIR = false;
};
struct SignalPipelineDiagnostics
{
    std::size_t m_InputFrames = 0;
    std::size_t m_OutputFrames = 0;
    std::optional<std::size_t> m_FilterDelay;
    std::size_t m_ResamplerLookahead = 0;
    std::optional<double> m_InputRMS;
    std::optional<double> m_OutputRMS;
    std::optional<double> m_RMSGain;
};
template <std::floating_point T> class SignalProcessingPipeline
{
  public:
    [[nodiscard]] SignalStatus Prepare(const SignalPipelineConfig& config);
    [[nodiscard]] SignalProcessResult Process(std::span<const T> input, std::span<T> output);
    [[nodiscard]] SignalStatus Finish();
    [[nodiscard]] SignalProcessResult Drain(std::span<T> output);
    void Reset();
    [[nodiscard]] SignalPipelineDiagnostics GetDiagnostics() const;
    [[nodiscard]] std::size_t GetStorageBytes() const;

  private:
    struct RMSAccumulator
    {
        double m_Scale = 0;
        double m_SquaredSum = 0;
        void Add(std::span<const T> samples);
        [[nodiscard]] std::optional<double> Get(std::size_t frames, std::size_t channels) const;
    };
    InterleavedSignalProcessor<T> m_Filter;
    StreamingResampler<T> m_Resampler;
    std::size_t m_Channels = 0;
    std::optional<std::size_t> m_FilterDelay;
    bool m_IsFinished = false;
    RMSAccumulator m_InputRMS;
    RMSAccumulator m_OutputRMS;
};
} // namespace Raven::math::signal
#include "Raven/Math/Signal/SignalProcessingPipeline.inl"
