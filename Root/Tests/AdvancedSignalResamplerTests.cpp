#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/RationalResampler.h"
namespace S = Raven::math::signal;
namespace T = SignalTests;
std::vector<double> Direct(std::span<const double> input, std::size_t l, std::size_t m)
{
    std::vector<double> output((input.size() * l + m - 1) / m);
    const double cutoff = .45 * std::min(1., static_cast<double>(l) / m);
    for (std::size_t j = 0; j < output.size(); ++j)
    {
        const double time = static_cast<double>(j * m) / l;
        const auto center = static_cast<std::ptrdiff_t>(std::floor(time));
        double sum = 0;
        double value = 0;
        for (std::ptrdiff_t i = -64; i <= 64; ++i)
        {
            const auto index = center + i;
            const double x = 2 * cutoff * (static_cast<double>(index) - time);
            const double sinc = x == 0 ? 1 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
            const double angle = std::numbers::pi * static_cast<double>(i) / 64;
            const double coefficient = 2 * cutoff * sinc * (.42 + .5 * std::cos(angle) + .08 * std::cos(2 * angle));
            sum += coefficient;
            if (index >= 0 && static_cast<std::size_t>(index) < input.size())
            {
                value += coefficient * input[index];
            }
        }
        output[j] = value / sum;
    }
    return output;
}
int main()
{
    T::Test test;
    for (const auto config : {S::RationalResamplerConfig{48000, 16000}, S::RationalResamplerConfig{32000, 48000},
                              S::RationalResamplerConfig{48000, 44100}, S::RationalResamplerConfig{44100, 48000},
                              S::RationalResamplerConfig{48000, 48000}})
    {
        auto design = S::RationalResamplerPlan<double>::Create(config);
        test.Check(design.m_Status == S::SignalStatus::Success, "plan");
        const auto& plan = design.m_Value;
        for (std::size_t count : {0u, 1u, 127u, 1001u, 48001u})
        {
            test.Check(plan.GetOutputCount(count).m_Value == (count * plan.GetL() + plan.GetM() - 1) / plan.GetM(),
                       "count");
        }
        for (int fixture = 0; fixture < 5; ++fixture)
        {
            std::vector<double> input(4096);
            if (fixture < 3)
            {
                input[fixture == 0 ? 0 : fixture == 1 ? 1536 : 4095] = 1;
            }
            else if (fixture == 3)
            {
                std::fill(input.begin(), input.end(), 1);
            }
            else
            {
                input = T::Noise(4096, 703);
            }
            std::vector<double> output(plan.GetOutputCount(input.size()).m_Value);
            const auto result = S::ResampleOffline<double>(plan, input, output);
            test.Check(result.m_Status == S::SignalStatus::Success && result.m_ProducedFrames == output.size(),
                       "offline");
            const auto expected = plan.GetL() == plan.GetM() ? input : Direct(input, plan.GetL(), plan.GetM());
            test.Check(T::Equal(output, expected), "independent sinc");
        }
    }
    const auto measure = [&](std::size_t from, std::size_t to, double inputTone, double outputTone)
    {
        const auto plan = S::RationalResamplerPlan<double>::Create({from, to}).m_Value;
        const auto input = T::Tone(from, static_cast<double>(from), inputTone);
        std::vector<double> output(plan.GetOutputCount(input.size()).m_Value);
        test.Check(S::ResampleOffline<double>(plan, input, output).m_Status == S::SignalStatus::Success,
                   "tone process");
        const double gain = T::Amplitude(output, static_cast<double>(to), outputTone, 256);
        std::cout << "Resampler " << from << "->" << to << " input=" << inputTone << " output=" << outputTone
                  << " gain=" << gain << '\n';
        return gain;
    };
    test.Check(T::Near(measure(48000, 16000, 1000, 1000), 1, .005, 0), "down pass");
    test.Check(measure(48000, 16000, 10000, 6000) <= .002, "down alias");
    test.Check(T::Near(measure(32000, 48000, 10000, 10000), 1, .005, 0), "up pass");
    test.Check(measure(32000, 48000, 10000, 22000) <= .002, "up image");
    test.Check(T::Near(measure(48000, 44100, 18000, 18000), 1, .005, 0), "noninteger pass");
    test.Check(measure(48000, 44100, 23500, 20600) <= .002, "noninteger alias");
    auto first = S::RationalResamplerPlan<double>::Create({48000, 44100}).m_Value;
    auto second = S::RationalResamplerPlan<double>::Create({44100, 48000}).m_Value;
    auto input = T::Tone(48000, 48000, 1000);
    std::vector<double> intermediate(first.GetOutputCount(input.size()).m_Value),
        output(second.GetOutputCount(intermediate.size()).m_Value);
    test.Check(S::ResampleOffline<double>(first, input, intermediate).m_Status == S::SignalStatus::Success &&
                   S::ResampleOffline<double>(second, intermediate, output).m_Status == S::SignalStatus::Success,
               "round trip");
    double squared = 0;
    for (std::size_t i = 256; i < input.size() - 256; ++i)
    {
        squared += std::pow(output[i] - input[i], 2);
    }
    const double rms = std::sqrt(squared / (input.size() - 512));
    std::cout << "Round trip RMS=" << rms << '\n';
    test.Check(rms <= .002, "round trip RMS");
    test.Check(S::RationalResamplerPlan<double>::Create({0, 1}).m_Status == S::SignalStatus::InvalidInput, "rate");
    test.Check(first.GetOutputCount(std::numeric_limits<std::size_t>::max()).m_Status != S::SignalStatus::Success,
               "count overflow");
    std::array<double, 1> tiny{42};
    test.Check(S::ResampleOffline<double>(first, input, tiny).m_Status == S::SignalStatus::InsufficientOutput &&
                   tiny[0] == 42,
               "capacity");
    const auto identity = S::RationalResamplerPlan<double>::Create({48000, 48000}).m_Value;
    const std::array<double, 2> signedZero{-0., 1.};
    std::array<double, 2> identityOutput{};
    test.Check(S::ResampleOffline<double>(identity, signedZero, identityOutput).m_Status == S::SignalStatus::Success &&
                   std::signbit(identityOutput[0]) && identity.GetLookahead() == 0,
               "identity exact");
    const auto floatPlan = S::RationalResamplerPlan<float>::Create({48000, 44100}).m_Value;
    std::vector<float> floatInput(1001, 1), floatOutput(floatPlan.GetOutputCount(1001).m_Value);
    test.Check(S::ResampleOffline<float>(floatPlan, floatInput, floatOutput).m_Status == S::SignalStatus::Success &&
                   T::Near(floatOutput[300], 1, 2e-5, 0),
               "float");
    return test.Finish("AdvancedSignalResamplerTests");
}
