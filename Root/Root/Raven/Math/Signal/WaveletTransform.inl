#pragma once
#include <bit>
namespace Raven::math::signal
{
template <std::floating_point T>
SignalStatus WaveletTransform(std::span<T> data, std::span<T> scratch, WaveletKind kind, std::size_t levels,
                              bool isInverse)
{
    const double root3 = std::sqrt(3.);
    const double denominator = 4 * std::sqrt(2.);
    const std::array<double, 2> haar{std::sqrt(.5), std::sqrt(.5)};
    const std::array<double, 4> db2{(1 + root3) / denominator, (3 + root3) / denominator, (3 - root3) / denominator,
                                    (1 - root3) / denominator};
    const std::array<double, 8> db4{.2303778133088965,   .7148465705529154,   .6308807679298589, -.027983769416859854,
                                    -.18703481171909309, .030841381835560764, .0328830116668852, -.010597401785069032};
    if (kind < WaveletKind::Haar || kind > WaveletKind::Daubechies4 || std::has_single_bit(data.size()) == false ||
        levels == 0 || levels > std::bit_width(data.size()) - 1 || scratch.size() < data.size() ||
        detail::Overlaps<T>(data, scratch) || detail::IsFinite<T>(data) == false)
    {
        return SignalStatus::InvalidInput;
    }
    const std::span<const double> h = kind == WaveletKind::Haar          ? std::span<const double>(haar)
                                      : kind == WaveletKind::Daubechies2 ? std::span<const double>(db2)
                                                                         : std::span<const double>(db4);
    if ((data.size() >> (levels - 1)) < h.size())
    {
        return SignalStatus::InvalidInput;
    }
    for (std::size_t stage = 0; stage < levels; ++stage)
    {
        const auto count = data.size() >> (isInverse ? levels - stage - 1 : stage);
        const auto half = count / 2;
        std::fill_n(scratch.begin(), count, T(0));
        for (std::size_t j = 0; j < half; ++j)
        {
            for (std::size_t k = 0; k < h.size(); ++k)
            {
                const T low = static_cast<T>(h[k]);
                const T high = static_cast<T>((k % 2 == 0 ? 1. : -1.) * h[h.size() - 1 - k]);
                const auto index = (2 * j + k) % count;
                if (isInverse)
                {
                    scratch[index] += low * data[j] + high * data[half + j];
                }
                else
                {
                    scratch[j] += low * data[index];
                    scratch[half + j] += high * data[index];
                }
            }
        }
        if (detail::IsFinite<T>(scratch.first(count)) == false)
        {
            return SignalStatus::NumericalFailure;
        }
        std::copy_n(scratch.begin(), count, data.begin());
    }
    return SignalStatus::Success;
}
} // namespace Raven::math::signal
