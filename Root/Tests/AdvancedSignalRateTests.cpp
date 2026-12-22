#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/LanczosResampler.h"
#include "Raven/Math/Signal/VariableRateResampler.h"
#include "Raven/Math/Signal/MultistageResampler.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
int main()
{
    T::Test test;
    auto input = T::Tone(48000, 48000, 1000);
    std::vector<double> output(16000);
    test.Check(S::ResampleLanczos<double>({48000, 16000}, 16, input, output).m_Status == S::SignalStatus::Success,
               "Lanczos");
    const double pass = T::Amplitude(output, 16000, 1000, 256);
    auto rejected = T::Tone(48000, 48000, 10000);
    test.Check(S::ResampleLanczos<double>({48000, 16000}, 16, rejected, output).m_Status == S::SignalStatus::Success,
               "alias");
    const double alias = T::Amplitude(output, 16000, 6000, 256);
    std::cout << "Lanczos pass=" << pass << " alias=" << alias << '\n';
    test.Check(T::Near(pass, 1, .01, 0) && alias <= .01, "Lanczos response");
    for (const auto config : {S::RationalResamplerConfig{32000, 48000}, S::RationalResamplerConfig{48000, 44100}})
    {
        const auto plan = S::LanczosResamplerPlan<double>::Create(config, 16);
        const auto frequency = config.m_InputRate == 32000 ? 10000. : 1000.;
        const auto source = T::Tone(config.m_InputRate, static_cast<double>(config.m_InputRate), frequency);
        std::vector<double> samples(plan.m_Value.GetOutputCount(source.size()).m_Value);
        test.Check(plan.m_Status == S::SignalStatus::Success &&
                       plan.m_Value.Process(source, samples).m_Status == S::SignalStatus::Success,
                   "Lanczos prepared");
        test.Check(T::Near(T::Amplitude(samples, static_cast<double>(config.m_OutputRate), frequency, 256), 1, .01, 0),
                   "Lanczos other pass");
        if (config.m_InputRate == 32000)
        {
            test.Check(T::Amplitude(samples, 48000, 22000, 256) <= .01, "Lanczos image");
        }
    }
    std::vector<double> ratios(65536);
    for (std::size_t i = 0; i < ratios.size(); ++i)
    {
        ratios[i] = i < 16384 ? 1 : i < 32768 ? .9 : 1.1;
    }
    S::VariableRateResampler<double> variable;
    test.Check(variable.Prepare(input.size(), ratios) == S::SignalStatus::Success, "variable prepare");
    const auto count = variable.GetPositions().size();
    std::vector<double> ref;
    for (std::size_t block : {1u, 7u, 257u, 4096u})
    {
        variable.Reset();
        std::vector<double> result(count);
        std::size_t consumed = 0, produced = 0;
        while (consumed < input.size())
        {
            const auto n = std::min(block, input.size() - consumed);
            auto step = variable.Write(std::span<const double>(input).subspan(consumed, n),
                                       std::span<double>(result).subspan(produced));
            test.Check(step.m_Status == S::SignalStatus::Success && step.m_ConsumedFrames == n, "variable write");
            if (step.m_ConsumedFrames == 0)
            {
                break;
            }
            consumed += step.m_ConsumedFrames;
            produced += step.m_ProducedFrames;
        }
        test.Check(variable.Finish() == S::SignalStatus::Success, "variable finish");
        const auto tail = variable.Drain(std::span<double>(result).subspan(produced));
        test.Check(tail.m_Status == S::SignalStatus::Completed && produced + tail.m_ProducedFrames == count,
                   "variable count");
        if (ref.empty())
        {
            ref = result;
        }
        else
        {
            test.Check(T::Equal(result, ref), "variable partition");
        }
    }
    double squared = 0;
    for (std::size_t i = 256; i + 256 < count; ++i)
    {
        const double time = static_cast<double>(variable.GetPositions()[i]) / 4294967296.;
        squared += std::pow(ref[i] - std::sin(2 * std::numbers::pi * 1000 * time / 48000), 2);
    }
    const double rms = std::sqrt(squared / (count - 512));
    std::cout << "Variable count=" << count << " RMS=" << rms << '\n';
    test.Check(rms <= .005, "variable phase");
    variable.Reset();
    std::vector<double> constrained(count);
    std::size_t accepted = 0;
    std::size_t created = 0;
    std::size_t calls = 0;
    while (accepted < input.size() && calls < 1000000)
    {
        const auto n = std::min<std::size_t>(257, input.size() - accepted);
        const auto capacity = std::min(count - created, std::array<std::size_t, 4>{0, 1, 13, 257}[calls++ % 4]);
        const auto step = variable.Write(std::span<const double>(input).subspan(accepted, n),
                                         std::span<double>(constrained).subspan(created, capacity));
        test.Check(step.m_Status == S::SignalStatus::Success || step.m_Status == S::SignalStatus::NeedOutput,
                   "variable backpressure");
        accepted += step.m_ConsumedFrames;
        created += step.m_ProducedFrames;
    }
    test.Check(accepted == input.size() && variable.Finish() == S::SignalStatus::Success,
               "variable finish constrained");
    const auto constrainedTail = variable.Drain(std::span<double>(constrained).subspan(created));
    test.Check(constrainedTail.m_Status == S::SignalStatus::Completed &&
                   created + constrainedTail.m_ProducedFrames == count && T::Equal(constrained, ref),
               "variable short output equality");
    S::MultistageResampler<double> stages;
    const std::array<S::RationalResamplerConfig, 2> config{{{48000, 24000}, {24000, 8000}}};
    test.Check(stages.Prepare(config, input.size()) == S::SignalStatus::Success, "multistage");
    output.resize(stages.GetOutputCount());
    test.Check(stages.Process(input, output).m_Status == S::SignalStatus::Success, "multistage output");
    test.Check(T::Near(T::Amplitude(output, 8000, 1000, 256), 1, .01, 0) && output.size() == 8000, "multistage pass");
    const std::array<S::RationalResamplerConfig, 2> fractional{{{48000, 36000}, {36000, 44100}}};
    for (std::size_t n : {1u, 1001u, 48001u})
    {
        test.Check(stages.Prepare(fractional, n) == S::SignalStatus::Success &&
                       stages.GetOutputCount() == (n * 147 + 159) / 160,
                   "multistage trim");
    }
    return test.Finish("AdvancedSignalRateTests");
}
