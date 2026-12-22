#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/SignalProcessingPipeline.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
std::vector<double> Run(T::Test& test, const S::SignalPipelineConfig& config, std::span<const double> input,
                        std::size_t block)
{
    S::SignalProcessingPipeline<double> pipeline;
    test.Check(pipeline.Prepare(config) == S::SignalStatus::Success, "pipeline prepare");
    const std::size_t channels = config.m_Channels;
    const auto count =
        S::RationalResamplerPlan<double>::Create(config.m_Rate).m_Value.GetOutputCount(input.size() / channels).m_Value;
    std::vector<double> output(count * channels);
    std::size_t consumed = 0;
    std::size_t produced = 0;
    std::size_t calls = 0;
    while (consumed < input.size() / channels && calls < 1000000)
    {
        const auto length = std::min(block, input.size() / channels - consumed);
        const auto capacity = std::min(count - produced, std::array<std::size_t, 4>{0, 1, 13, 4096}[calls++ % 4]);
        const auto result =
            pipeline.Process(input.subspan(consumed * channels, length * channels),
                             std::span<double>(output).subspan(produced * channels, capacity * channels));
        test.Check(result.m_Status == S::SignalStatus::Success || result.m_Status == S::SignalStatus::NeedOutput,
                   "write");
        if (result.m_Status != S::SignalStatus::Success && result.m_Status != S::SignalStatus::NeedOutput)
        {
            return {};
        }
        consumed += result.m_ConsumedFrames;
        produced += result.m_ProducedFrames;
    }
    test.Check(consumed == input.size() / channels && pipeline.Finish() == S::SignalStatus::Success, "finish");
    const auto tail = pipeline.Drain(std::span<double>(output).subspan(produced * channels));
    produced += tail.m_ProducedFrames;
    test.Check(tail.m_Status == S::SignalStatus::Completed && produced == count, "drain count");
    const auto diagnostics = pipeline.GetDiagnostics();
    test.Check(diagnostics.m_InputFrames == consumed && diagnostics.m_OutputFrames == produced &&
                   diagnostics.m_ResamplerLookahead == 64,
               "diagnostics");
    test.Check(config.m_UseIIR ? diagnostics.m_FilterDelay.has_value() == false : diagnostics.m_FilterDelay == 64,
               "filter delay");
    double inputSquares = 0;
    double outputSquares = 0;
    for (double value : input)
    {
        inputSquares += value * value;
    }
    for (double value : output)
    {
        outputSquares += value * value;
    }
    test.Check(diagnostics.m_InputRMS && diagnostics.m_OutputRMS && diagnostics.m_RMSGain &&
                   T::Near(*diagnostics.m_InputRMS, std::sqrt(inputSquares / input.size())) &&
                   T::Near(*diagnostics.m_OutputRMS, std::sqrt(outputSquares / output.size())) &&
                   T::Near(*diagnostics.m_RMSGain, *diagnostics.m_OutputRMS / *diagnostics.m_InputRMS),
               "RMS diagnostics");
    pipeline.Reset();
    test.Check(pipeline.GetDiagnostics().m_InputFrames == 0 && pipeline.GetDiagnostics().m_OutputFrames == 0, "reset");
    test.Check(pipeline.GetDiagnostics().m_InputRMS.has_value() == false, "reset diagnostics");
    return output;
}
std::vector<double> Reference(T::Test& test, const S::SignalPipelineConfig& config, std::span<const double> input)
{
    const auto plan = S::RationalResamplerPlan<double>::Create(config.m_Rate).m_Value;
    const auto frames = input.size() / 2;
    const auto count = plan.GetOutputCount(frames).m_Value;
    std::vector<double> result(count * 2);
    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        std::vector<double> mono(frames), filtered(frames), output(count);
        for (std::size_t i = 0; i < frames; ++i)
        {
            mono[i] = input[i * 2 + channel];
        }
        if (config.m_UseIIR)
        {
            S::SOSFilter<double> filter;
            auto sections = S::DesignButterworth<double>(config.m_IIR).m_Value;
            test.Check(filter.Prepare(sections) == S::SignalStatus::Success &&
                           filter.Process(mono, filtered).m_Status == S::SignalStatus::Success,
                       "reference IIR");
        }
        else
        {
            S::FIRFilter<double> filter;
            auto coefficients = S::DesignFIR<double>(config.m_FIR).m_Value;
            test.Check(filter.Prepare(coefficients.m_Taps) == S::SignalStatus::Success &&
                           filter.Process(mono, filtered).m_Status == S::SignalStatus::Success,
                       "reference FIR");
        }
        test.Check(S::ResampleOffline<double>(plan, filtered, output).m_Status == S::SignalStatus::Success,
                   "reference resampling");
        for (std::size_t i = 0; i < count; ++i)
        {
            result[2 * i + channel] = output[i];
        }
    }
    return result;
}
double Snr(std::span<const double> values, double rate, double frequency, std::size_t guard)
{
    double ss = 0, cc = 0, sc = 0, sy = 0, cy = 0;
    for (std::size_t i = guard; i < values.size() - guard; ++i)
    {
        const double phase = 2 * std::numbers::pi * frequency * i / rate;
        const double s = std::sin(phase);
        const double c = std::cos(phase);
        ss += s * s;
        cc += c * c;
        sc += s * c;
        sy += s * values[i];
        cy += c * values[i];
    }
    const double determinant = ss * cc - sc * sc;
    const double a = (sy * cc - cy * sc) / determinant;
    const double b = (cy * ss - sy * sc) / determinant;
    double signal = 0, noise = 0;
    for (std::size_t i = guard; i < values.size() - guard; ++i)
    {
        const double phase = 2 * std::numbers::pi * frequency * i / rate;
        const double predicted = a * std::sin(phase) + b * std::cos(phase);
        signal += predicted * predicted;
        noise += std::pow(values[i] - predicted, 2);
    }
    return 10 * std::log10(signal / noise);
}
int main()
{
    T::Test test;
    std::vector<double> input(192000);
    for (std::size_t i = 0; i < 96000; ++i)
    {
        const double t = static_cast<double>(i) / 48000;
        input[2 * i] = std::sin(2 * std::numbers::pi * 1000 * t) + .5 * std::sin(2 * std::numbers::pi * 10000 * t);
        input[2 * i + 1] =
            .5 * std::sin(2 * std::numbers::pi * 500 * t) + .25 * std::sin(2 * std::numbers::pi * 12000 * t);
    }
    for (bool useIIR : {false, true})
    {
        S::SignalPipelineConfig config;
        config.m_UseIIR = useIIR;
        const auto expected = Reference(test, config, input);
        for (std::size_t block : {1u, 7u, 64u, 257u, 4096u})
        {
            const auto output = Run(test, config, input, block);
            test.Check(T::Equal(output, expected), "pipeline partition");
        }
        for (std::size_t channel = 0; channel < 2; ++channel)
        {
            std::vector<double> mono(96000), out(32000);
            for (std::size_t i = 0; i < mono.size(); ++i)
            {
                mono[i] = input[2 * i + channel];
            }
            for (std::size_t i = 0; i < out.size(); ++i)
            {
                out[i] = expected[2 * i + channel];
            }
            const double f = channel == 0 ? 1000 : 500;
            const double alias = channel == 0 ? 6000 : 4000;
            const double gain = T::Amplitude(out, 16000, f, 512) / (channel == 0 ? 1 : .5);
            const double rejected = T::Amplitude(out, 16000, alias, 512) / (channel == 0 ? .5 : .25);
            const double improvement = Snr(out, 16000, f, 512) - Snr(mono, 48000, f, 1536);
            const double ref = useIIR ? std::abs(S::EvaluateSOSResponse<double>(
                                                     S::DesignButterworth<double>(config.m_IIR).m_Value, 48000, f)
                                                     .m_Value)
                                      : 1.;
            double sine = 0;
            double cosine = 0;
            // 端512を除く区間は両 tone の整数周期なので、直交射影で位相を独立測定できます。
            for (std::size_t i = 512; i < out.size() - 512; ++i)
            {
                const double angle = 2 * std::numbers::pi * f * static_cast<double>(i) / 16000;
                sine += out[i] * std::sin(angle);
                cosine += out[i] * std::cos(angle);
            }
            const double phase = std::atan2(cosine, sine);
            const double expectedPhase = useIIR ? std::arg(S::EvaluateSOSResponse<double>(
                S::DesignButterworth<double>(config.m_IIR).m_Value, 48000, f).m_Value) :
                -2 * std::numbers::pi * f * 64 / 48000;
            const double phaseError = std::remainder(phase - expectedPhase, 2 * std::numbers::pi);
            test.Check(std::abs(phaseError) <= 1e-6, "pipeline phase and latency");
            std::cout << "Pipeline IIR=" << useIIR << " ch=" << channel << " gain=" << gain << " alias=" << rejected
                      << " SNR improvement dB=" << improvement << " phase_error=" << phaseError << '\n';
            test.Check(T::Near(gain, ref, .01, 0) && rejected <= .002 && improvement >= 35, "application response");
        }
        auto noise = T::Noise(input.size(), 705);
        auto combined = input;
        for (std::size_t i = 0; i < noise.size(); ++i)
        {
            noise[i] *= .05;
            combined[i] += noise[i];
        }
        const auto noiseOnly = Reference(test, config, noise);
        const auto filtered = Run(test, config, combined, 257);
        double sum = 0;
        double original = 0;
        for (std::size_t i = 0; i < filtered.size(); ++i)
        {
            test.Check(T::Near(filtered[i], expected[i] + noiseOnly[i], 1e-8, 0), "linear decomposition");
            sum += noiseOnly[i] * noiseOnly[i];
        }
        for (double x : noise)
        {
            original += x * x;
        }
        const double inputRms = std::sqrt(original / noise.size());
        const double outputRms = std::sqrt(sum / noiseOnly.size());
        std::cout << "Pipeline noise RMS " << inputRms << " -> " << outputRms << '\n';
        test.Check(outputRms < inputRms, "noise RMS");
    }
    return test.Finish("AdvancedSignalPipelineTests");
}
