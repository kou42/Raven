#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/StreamingResampler.h"
#include "Raven/Math/Signal/InterleavedSignalProcessor.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
template <typename TProcessor>
std::vector<double> Drive(T::Test& test, TProcessor& processor, std::span<const double> input, std::size_t channels,
                          std::size_t block)
{
    std::vector<double> generated;
    std::size_t consumed = 0;
    std::size_t calls = 0;
    while (consumed < input.size() / channels && calls < 1000000)
    {
        const auto length = std::min(block, input.size() / channels - consumed);
        auto capacity = std::array<std::size_t, 4>{0, 1, 13, 257}[calls++ % 4];
        std::vector<double> buffer(capacity * channels);
        const auto result = processor.Write(input.subspan(consumed * channels, length * channels), buffer);
        test.Check(result.m_Status == S::SignalStatus::Success || result.m_Status == S::SignalStatus::NeedOutput,
                   "stream write");
        if (result.m_Status != S::SignalStatus::Success && result.m_Status != S::SignalStatus::NeedOutput)
        {
            return generated;
        }
        consumed += result.m_ConsumedFrames;
        generated.insert(generated.end(), buffer.begin(), buffer.begin() + result.m_ProducedFrames * channels);
    }
    test.Check(consumed == input.size() / channels, "consumed all");
    test.Check(processor.Finish() == S::SignalStatus::Success && processor.Finish() == S::SignalStatus::Success,
               "finish idempotent");
    for (std::size_t attempts = 0; attempts < 1000000; ++attempts)
    {
        std::vector<double> buffer(13 * channels);
        const auto result = processor.Drain(buffer);
        generated.insert(generated.end(), buffer.begin(), buffer.begin() + result.m_ProducedFrames * channels);
        if (result.m_Status == S::SignalStatus::Completed)
        {
            test.Check(processor.Drain(buffer).m_ProducedFrames == 0, "drain idempotent");
            return generated;
        }
        test.Check(result.m_Status == S::SignalStatus::NeedOutput, "drain");
        if (result.m_Status != S::SignalStatus::NeedOutput)
        {
            return generated;
        }
    }
    test.Check(false, "drain budget");
    return generated;
}
int main()
{
    T::Test test;
    const auto noise = T::Noise(8193, 704);
    const auto fir = S::DesignFIR<double>({}).m_Value;
    const auto iir = S::DesignButterworth<double>({}).m_Value;
    for (std::size_t channels : {2u, 8u})
    {
        std::vector<double> input(noise.size() * channels);
        for (std::size_t i = 0; i < noise.size(); ++i)
        {
            for (std::size_t c = 0; c < channels; ++c)
            {
                input[i * channels + c] = c == 0 ? (i == 0 ? 1. : 0.) : c == 1 ? 0. : noise[i] * c;
            }
        }
        for (bool useIIR : {false, true})
        {
            std::vector<double> expected(input.size());
            for (std::size_t c = 0; c < channels; ++c)
            {
                std::vector<double> mono(noise.size()), out(noise.size());
                for (std::size_t i = 0; i < mono.size(); ++i)
                {
                    mono[i] = input[i * channels + c];
                }
                if (useIIR)
                {
                    S::SOSFilter<double> filter;
                    test.Check(filter.Prepare(iir) == S::SignalStatus::Success &&
                                   filter.Process(mono, out).m_Status == S::SignalStatus::Success,
                               "mono SOS");
                }
                else
                {
                    S::FIRFilter<double> filter;
                    test.Check(filter.Prepare(fir.m_Taps) == S::SignalStatus::Success &&
                                   filter.Process(mono, out).m_Status == S::SignalStatus::Success,
                               "mono FIR");
                }
                for (std::size_t i = 0; i < mono.size(); ++i)
                {
                    expected[i * channels + c] = out[i];
                }
            }
            S::InterleavedSignalProcessor<double> filter;
            test.Check((useIIR ? filter.PrepareSOS(iir, channels) : filter.PrepareFIR(fir.m_Taps, channels)) ==
                           S::SignalStatus::Success,
                       "interleaved prepare");
            for (std::size_t block : {1u, 7u, 64u, 257u, 4096u})
            {
                filter.Reset();
                std::vector<double> output(input.size());
                for (std::size_t i = 0; i < noise.size(); i += block)
                {
                    const auto length = std::min(block, noise.size() - i) * channels;
                    test.Check(filter.Process(std::span<const double>(input).subspan(i * channels, length),
                                              std::span<double>(output).subspan(i * channels, length))
                                       .m_Status == S::SignalStatus::Success,
                               "block");
                    test.Check(filter.Process({}, {}).m_Status == S::SignalStatus::Success, "empty block");
                }
                test.Check(T::Equal(output, expected), "channel isolation and partition");
            }
        }
    }
    for (const auto config : {S::RationalResamplerConfig{48000, 16000}, S::RationalResamplerConfig{32000, 48000},
                              S::RationalResamplerConfig{48000, 44100}, S::RationalResamplerConfig{48000, 48000}})
    {
        const auto plan = S::RationalResamplerPlan<double>::Create(config).m_Value;
        for (auto count : {0u, 1u, 63u, 64u, 65u, 1001u, 8193u})
        {
            std::vector<double> input(noise.begin(), noise.begin() + count);
            std::vector<double> expected(plan.GetOutputCount(input.size()).m_Value);
            test.Check(S::ResampleOffline<double>(plan, input, expected).m_Status == S::SignalStatus::Success,
                       "offline");
            S::StreamingResampler<double> stream;
            test.Check(stream.Prepare(plan) == S::SignalStatus::Success, "stream prepare");
            for (auto block : {1u, 7u, 64u, 257u, 4096u})
            {
                stream.Reset();
                auto output = Drive(test, stream, input, 1, block);
                test.Check(T::Equal(output, expected), "stream offline equality");
                test.Check(stream.GetHistoryCapacity() == 2 * plan.GetLookahead() + 1 &&
                               stream.GetProducedFrames() == expected.size(),
                           "history and count");
                test.Check(stream.Write({}, {}).m_Status == S::SignalStatus::InvalidState, "write after finish");
            }
        }
    }
    const auto plan = S::RationalResamplerPlan<double>::Create({32000, 48000}).m_Value;
    std::vector<double> two(2002);
    for (std::size_t i = 0; i < 1001; ++i)
    {
        two[2 * i] = noise[i];
    }
    S::StreamingResampler<double> stereo;
    test.Check(stereo.Prepare(plan, 2) == S::SignalStatus::Success, "stereo prepare");
    auto output = Drive(test, stereo, two, 2, 7);
    std::vector<double> expected(plan.GetOutputCount(1001).m_Value);
    test.Check(S::ResampleOffline<double>(plan, std::span<const double>(noise).first(1001), expected).m_Status ==
                   S::SignalStatus::Success,
               "mono expected");
    test.Check(output.size() == expected.size() * 2, "stereo length");
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        test.Check(T::Near(output[2 * i], expected[i]) && output[2 * i + 1] == 0, "stereo isolation");
    }
    std::cout << "Streaming bounded history=" << stereo.GetHistoryCapacity() << " frames\n";
    S::InterleavedSignalProcessor<double> transaction;
    const std::array<double, 3> overflowTaps{2, 1, 0};
    test.Check(transaction.PrepareFIR(overflowTaps, 2) == S::SignalStatus::Success, "transaction prepare");
    std::array<double, 4> transactionInput{.25, .25, 1, std::numeric_limits<double>::max()};
    std::array<double, 4> transactionOutput{42, 42, 42, 42};
    const auto failed = transaction.Process(transactionInput, transactionOutput);
    test.Check(failed.m_Status == S::SignalStatus::NumericalFailure && failed.m_ConsumedFrames == 1 &&
                   failed.m_ProducedFrames == 1 && transactionOutput[2] == 42 && transactionOutput[3] == 42,
               "atomic failed frame");
    const std::array<double, 2> retry{0, 0};
    std::array<double, 2> retryOutput{};
    test.Check(transaction.Process(retry, retryOutput).m_Status == S::SignalStatus::Success && retryOutput[0] == .25 &&
                   retryOutput[1] == .25,
               "retry retained both channel states");
    const std::array<S::BiquadCoefficients<double>, 1> sections{{{2, 1, 0, 0, 0}}};
    test.Check(transaction.PrepareSOS(sections, 2) == S::SignalStatus::Success, "SOS transaction prepare");
    transactionOutput.fill(42);
    const auto failedSOS = transaction.Process(transactionInput, transactionOutput);
    test.Check(failedSOS.m_Status == S::SignalStatus::NumericalFailure && failedSOS.m_ProducedFrames == 1 &&
                   transactionOutput[2] == 42 &&
                   transaction.Process(retry, retryOutput).m_Status == S::SignalStatus::Success &&
                   retryOutput[0] == .25 && retryOutput[1] == .25,
               "SOS transaction retry");
    stereo.Reset();
    const std::array<double, 2> invalid{1, std::numeric_limits<double>::quiet_NaN()};
    test.Check(stereo.Write(invalid, retryOutput).m_Status == S::SignalStatus::InvalidInput &&
                   stereo.GetReceivedFrames() == 0,
               "nonfinite unchanged");
    test.Check(stereo.Write(retryOutput, retryOutput).m_Status == S::SignalStatus::InvalidInput &&
                   stereo.GetReceivedFrames() == 0,
               "overlap");
    test.Check(stereo.Drain(retryOutput).m_Status == S::SignalStatus::InvalidState, "drain before finish");
    S::StreamingResampler<double> eight;
    test.Check(eight.Prepare(plan, 8) == S::SignalStatus::Success, "eight prepare");
    std::vector<double> eightInput(1001 * 8);
    for (std::size_t i = 0; i < 1001; ++i)
    {
        for (std::size_t c = 0; c < 8; ++c)
        {
            eightInput[i * 8 + c] = noise[i] * static_cast<double>(c);
        }
    }
    const auto eightOutput = Drive(test, eight, eightInput, 8, 257);
    test.Check(eightOutput.size() == expected.size() * 8, "eight count");
    if (eightOutput.size() == expected.size() * 8)
    {
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            for (std::size_t c = 0; c < 8; ++c)
            {
                test.Check(T::Near(eightOutput[i * 8 + c], expected[i] * static_cast<double>(c)),
                           "eight channel isolation");
            }
        }
    }
    return test.Finish("AdvancedSignalStreamingTests");
}
