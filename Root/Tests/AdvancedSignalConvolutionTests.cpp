#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/PartitionedConvolution.h"
#include "Raven/Math/Signal/Convolution.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
int main()
{
    T::Test test;
    const auto input = T::Noise(8193, 851);
    for (auto size : {1u, 33u, 129u, 513u, 4095u})
    {
        auto kernel = T::Noise(size, 852);
        for (auto& x : kernel)
        {
            x /= size;
        }
        const auto ref = Raven::math::Convolve<double>(input, kernel);
        const auto fft = S::FFTConvolve<double>(input, kernel);
        test.Check(fft.m_Status == S::SignalStatus::Success && T::Equal(fft.m_Value, ref), "FFT full");
        for (auto mode : {S::FFTConvolutionMode::OverlapAdd, S::FFTConvolutionMode::OverlapSave,
                          S::FFTConvolutionMode::Partitioned})
        {
            S::StreamingFFTConvolution<double> stream;
            test.Check(stream.Prepare(kernel, 128, mode) == S::SignalStatus::Success, "prepare");
            std::vector<double> out(ref.size());
            std::size_t consumed = 0, produced = 0;
            while (consumed < input.size())
            {
                const auto step = stream.Write(std::span<const double>(input).subspan(
                                                   consumed, std::min<std::size_t>(257, input.size() - consumed)),
                                               std::span<double>(out).subspan(produced));
                test.Check(step.m_Status == S::SignalStatus::Success, "write");
                if (step.m_ConsumedFrames == 0)
                {
                    break;
                }
                consumed += step.m_ConsumedFrames;
                produced += step.m_ProducedFrames;
            }
            test.Check(stream.Finish() == S::SignalStatus::Success, "finish");
            const auto tail = stream.Drain(std::span<double>(out).subspan(produced));
            test.Check(tail.m_Status == S::SignalStatus::Completed && produced + tail.m_ProducedFrames == ref.size(),
                       "full count");
            double max = 0;
            for (std::size_t i = 0; i < ref.size(); ++i)
            {
                max = std::max(max, std::abs(ref[i] - out[i]));
            }
            std::cout << "Convolution M=" << size << " mode=" << static_cast<int>(mode) << " max=" << max << '\n';
            test.Check(max <= 1e-9, "stream direct");
        }
    }
    const auto longerInput = T::Noise(48000, 853);
    for (std::size_t size : {16384u, 65536u})
    {
        auto kernel = T::Noise(size, 853);
        for (auto& x : kernel)
        {
            x /= size;
        }
        const auto expected = S::FFTConvolve<double>(longerInput, kernel);
        S::StreamingFFTConvolution<double> stream;
        test.Check(stream.Prepare(kernel, 256, S::FFTConvolutionMode::Partitioned) == S::SignalStatus::Success,
                   "long prepare");
        std::vector<double> output(expected.m_Value.size());
        std::size_t consumed = 0, produced = 0, calls = 0;
        while (consumed < longerInput.size() && calls < 1000000)
        {
            const auto length = std::min<std::size_t>(257, longerInput.size() - consumed);
            const auto capacity =
                std::min(output.size() - produced, std::array<std::size_t, 4>{0, 1, 13, 257}[calls++ % 4]);
            const auto step = stream.Write(std::span<const double>(longerInput).subspan(consumed, length),
                                           std::span<double>(output).subspan(produced, capacity));
            test.Check(step.m_Status == S::SignalStatus::Success || step.m_Status == S::SignalStatus::NeedOutput,
                       "partitioned backpressure");
            consumed += step.m_ConsumedFrames;
            produced += step.m_ProducedFrames;
        }
        test.Check(consumed == longerInput.size() && stream.Finish() == S::SignalStatus::Success, "long finish");
        while (produced < output.size())
        {
            const auto step = stream.Drain(
                std::span<double>(output).subspan(produced, std::min<std::size_t>(257, output.size() - produced)));
            if (step.m_ProducedFrames == 0)
            {
                break;
            }
            produced += step.m_ProducedFrames;
        }
        test.Check(produced == output.size(), "long full count");
        double squared = 0;
        for (std::size_t i = 0; i < output.size(); ++i)
        {
            squared += std::pow(output[i] - expected.m_Value[i], 2);
        }
        const double rms = std::sqrt(squared / output.size());
        std::cout << "Long partition M=" << size << " RMS=" << rms << '\n';
        test.Check(rms <= 1e-9, "long partition reference");
    }
    return test.Finish("AdvancedSignalConvolutionTests");
}
