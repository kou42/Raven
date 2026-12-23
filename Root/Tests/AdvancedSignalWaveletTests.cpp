#include "AdvancedSignalTestSupport.h"
#include "Raven/Math/Signal/WaveletTransform.h"
#include <numeric>
namespace S = Raven::math::signal;
namespace T = SignalTests;
int main()
{
    T::Test test;
    for (auto kind : {S::WaveletKind::Haar, S::WaveletKind::Daubechies2, S::WaveletKind::Daubechies4})
    {
        for (std::size_t n : {64u, 1024u, 4096u})
        {
            auto input = T::Noise(n, 842);
            auto data = input;
            std::vector<double> scratch(n);
            test.Check(S::WaveletTransform<double>(data, scratch, kind, 4) == S::SignalStatus::Success, "analysis");
            const auto energy = [](auto& v) { return std::inner_product(v.begin(), v.end(), v.begin(), 0.); };
            test.Check(T::Near(energy(data), energy(input)), "Parseval");
            test.Check(S::WaveletTransform<double>(data, scratch, kind, 4, true) == S::SignalStatus::Success,
                       "synthesis");
            double squared = 0;
            for (std::size_t i = 0; i < n; ++i)
            {
                squared += std::pow(input[i] - data[i], 2);
            }
            const double rms = std::sqrt(squared / n);
            std::cout << "DWT kind=" << static_cast<int>(kind) << " n=" << n << " RMS=" << rms << '\n';
            test.Check(rms <= 1e-11, "reconstruction");
        }
    }
    auto noise = T::Noise(4096, 842);
    std::vector<float> samples(noise.size());
    std::vector<float> scratch(4096);
    std::transform(noise.begin(), noise.end(), samples.begin(), [](double value) { return static_cast<float>(value); });
    const auto original = samples;
    test.Check(S::WaveletTransform<float>(samples, scratch, S::WaveletKind::Daubechies4, 10) ==
                       S::SignalStatus::Success &&
                   S::WaveletTransform<float>(samples, scratch, S::WaveletKind::Daubechies4, 10, true) ==
                       S::SignalStatus::Success,
               "db4 float maximum level");
    double error = 0;
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        error += std::pow(samples[i] - original[i], 2);
    }
    test.Check(std::sqrt(error / samples.size()) <= 2e-5, "db4 float RMS");
    const auto clean = T::Tone(4096, 4096, 7);
    auto noisy = clean;
    double before = 0;
    for (std::size_t i = 0; i < noisy.size(); ++i)
    {
        noisy[i] += .1 * noise[i];
        before += std::pow(noisy[i] - clean[i], 2);
    }
    std::vector<double> work(noisy.size());
    test.Check(S::WaveletTransform<double>(noisy, work, S::WaveletKind::Daubechies4, 4) == S::SignalStatus::Success,
               "denoise analysis");
    for (std::size_t i = noisy.size() / 16; i < noisy.size(); ++i)
    {
        noisy[i] = std::copysign(std::max(0., std::abs(noisy[i]) - .15), noisy[i]);
    }
    test.Check(S::WaveletTransform<double>(noisy, work, S::WaveletKind::Daubechies4, 4, true) ==
                   S::SignalStatus::Success,
               "denoise synthesis");
    double after = 0;
    for (std::size_t i = 0; i < noisy.size(); ++i)
    {
        after += std::pow(noisy[i] - clean[i], 2);
    }
    std::cout << "Wavelet denoise RMS " << std::sqrt(before / noisy.size()) << " -> " << std::sqrt(after / noisy.size())
              << '\n';
    test.Check(after < before, "denoise fixture");
    return test.Finish("AdvancedSignalWaveletTests");
}
