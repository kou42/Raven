#include "Raven/Math/MathGraphics.h"
#include "Raven/Math/Sampling/PoissonDisk.h"
#include "Raven/Math/Random/RandomEngine.h"
#include "Raven/Math/Sampling/Scrambling.h"
#include "Raven/Math/Signal/FourierND.h"

#include <cstdio>
#include <numeric>
#include <set>

namespace
{
using namespace Raven::math;
int g_Failures = 0;

void Check(bool isValid, const char* pDescription)
{
    if (isValid == false)
    {
        ++g_Failures;
        std::fprintf(stderr, "Math expansion phase 5 failed: %s\n", pDescription);
    }
}

template<std::floating_point T>
void TestFourier()
{
    using C = std::complex<T>;
    constexpr T tolerance = T{512} * std::numeric_limits<T>::epsilon();
    const auto near = [](auto a, auto b) { return std::abs(a - b) <= tolerance; };
    for (const auto size : {std::size_t{1}, std::size_t{7}, std::size_t{8}, std::size_t{10}, std::size_t{64}})
    {
        const auto plan = FftPlan<T>::Create(size);
        Check(plan.has_value(), "FFT length accepted");
        if (plan.has_value() == false)
        {
            continue;
        }
        std::vector<C> input(size);
        std::vector<T> real(size);
        for (std::size_t i = 0; i < size; ++i)
        {
            real[i] = std::sin(static_cast<T>(i) * T{0.5});
            input[i] = {real[i], std::cos(static_cast<T>(i))};
        }
        const auto reference = Dft<T>(input);
        auto actual = input;
        auto simd = input;
        std::vector<C> scratch(plan->GetScratchSize());
        Check(plan->Execute(actual, scratch) &&
              std::ranges::equal(actual, reference, [=](C a, C b) { return std::abs(a - b) <= tolerance * static_cast<T>(size); }),
              "planned FFT matches DFT");
        Check(plan->Execute(simd, scratch, FftDirection::Forward, FftExecution::Simd) &&
              std::ranges::equal(simd, actual, near), "packed SIMD butterflies match scalar");
        T timeEnergy{};
        T frequencyEnergy{};
        for (std::size_t i = 0; i < size; ++i)
        {
            timeEnergy += std::norm(input[i]);
            frequencyEnergy += std::norm(actual[i]) / static_cast<T>(size);
        }
        Check(std::abs(timeEnergy - frequencyEnergy) <= tolerance * static_cast<T>(size), "Parseval");
        Check(plan->Execute(actual, scratch, FftDirection::Inverse) && std::ranges::equal(actual, input, near),
              "planned inverse normalization");
        std::vector<C> half(size / 2 + 1);
        std::vector<C> realScratch(size + scratch.size());
        std::vector<T> reconstructed(size);
        std::vector<C> realComplex(size);
        std::ranges::copy(real, realComplex.begin());
        const auto realReference = Dft<T>(realComplex);
        Check(plan->ExecuteReal(real, half, realScratch) && half.front().imag() == T{} &&
              (size % 2 != 0 || half.back().imag() == T{}) &&
              std::ranges::equal(half, std::span{realReference}.first(half.size()),
                                 [=](C a, C b) { return std::abs(a - b) <= tolerance * static_cast<T>(size); }) &&
              plan->ExecuteInverseReal(half, reconstructed, realScratch) && std::ranges::equal(real, reconstructed, near),
              "real half spectrum and reconstruction");
    }
    const auto plan = FftPlan<T>::Create(4);
    const std::array<T, 7> signal{1, 1, 1, 1, 1, 1, 9};
    const auto stft = Stft<T>(signal, *plan, 2, StftWindow::Hann);
    Check(stft.has_value() && stft->m_FrameCount == 2 && stft->m_BinCount == 3 &&
          near(stft->m_Bins[0], C{T{1.5}}) && near(stft->m_Bins[3], C{T{1.5}}) &&
          Stft<T>(signal, *plan, 0, StftWindow::Rectangular).has_value() == false, "STFT symmetric Hann and complete frames");
}

template<std::floating_point T, std::size_t Rank>
void TestNd(const std::array<std::size_t, Rank>& lengths, const std::array<std::size_t, Rank>& strides)
{
    using C = std::complex<T>;
    std::vector<FftPlan<T>> axes;
    std::size_t extent = 1;
    std::size_t scratchSize = 0;
    for (std::size_t axis = 0; axis < Rank; ++axis)
    {
        auto plan = FftPlan<T>::Create(lengths[axis]);
        scratchSize = std::max(scratchSize, plan->GetSize() + plan->GetScratchSize());
        axes.push_back(std::move(*plan));
        extent += (lengths[axis] - 1) * strides[axis];
    }
    const C padding{99, -9};
    std::vector<C> data(extent, padding);
    std::vector<C> expected(extent, padding);
    for (std::size_t i = 0; i < extent; ++i)
    {
        std::size_t offset = i;
        T phase{};
        for (std::size_t axis = 0; axis < Rank; ++axis)
        {
            const auto k = offset / strides[axis];
            phase += static_cast<T>(k) / static_cast<T>(lengths[axis]);
            offset %= strides[axis];
            if (k >= lengths[axis])
            {
                offset = extent;
                break;
            }
        }
        if (offset == 0)
        {
            data[i] = C{};
            expected[i] = std::polar(T{1}, -TwoPiV<T> * phase);
        }
    }
    const auto impulse = std::accumulate(strides.begin(), strides.end(), std::size_t{});
    data[impulse] = C{1};
    const auto input = data;
    std::vector<C> scratch(scratchSize);
    const auto near = [](C a, C b) { return std::abs(a - b) <= T{256} * std::numeric_limits<T>::epsilon(); };
    Check(FftND<T>(data, axes, strides, scratch) && std::ranges::equal(data, expected, near) &&
          FftND<T>(data, axes, strides, scratch, FftDirection::Inverse) && std::ranges::equal(data, input, near),
          "strided non-square or non-cubic transform and padding");
    auto badStrides = strides;
    badStrides[0] = 1;
    const auto before = data;
    Check(FftND<T>(data, axes, badStrides, scratch) == false && data == before, "overlapping strides rejected before write");
}

template<std::floating_point T>
void TestSH()
{
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    std::vector<SphericalHarmonicsSample<T>> samples;
    const T node = std::sqrt(T{3} / T{5});
    for (const T z : {-node, T{}, node})
    {
        for (int i = 0; i < 8; ++i)
        {
            const T phi = TwoPiV<T> * static_cast<T>(i) / T{8};
            const T radial = std::sqrt(T{1} - z * z);
            const T weight = (z == T{} ? T{8} : T{5}) / T{9} * TwoPiV<T> / T{8};
            samples.push_back({{radial * std::cos(phi), radial * std::sin(phi), z}, T{}, weight});
        }
    }
    bool isOrthonormal = true;
    for (std::size_t band = 0; band < 9; ++band)
    {
        for (auto& sample : samples)
        {
            sample.m_Value = EvaluateSphericalHarmonicsL2(sample.m_Direction)[band];
        }
        const auto projection = ProjectSphericalHarmonicsL2<T>(samples);
        if (projection.has_value() == false)
        {
            isOrthonormal = false;
            break;
        }
        for (std::size_t i = 0; i < projection->size(); ++i)
        {
            isOrthonormal = isOrthonormal && std::abs((*projection)[i] - (i == band ? T{1} : T{})) <= tolerance;
        }
    }
    Check(isOrthonormal, "SH projection orthonormality");
    const SphericalHarmonicsL2<T> coefficients{1, 2, -2, 3, 4, 1, -3, 2, -1};
    const DenseMatrix<T, 3> rotation{{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}};
    const auto rotated = RotateSphericalHarmonicsL2(coefficients, rotation);
    const auto inverse = DenseTranspose(rotation);
    Check(std::ranges::all_of(samples, [&](const auto& sample)
    {
        return std::abs(ReconstructSphericalHarmonicsL2(rotated, sample.m_Direction) -
               ReconstructSphericalHarmonicsL2(coefficients, DenseMultiply(inverse, sample.m_Direction))) <= tolerance;
    }), "SH active rotation");
    const auto constant = ConvolveSphericalHarmonicsL2(coefficients,
        std::array<T, 3>{T{1} / std::sqrt(T{4} * PiV<T>), 0, 0});
    Check(std::abs(constant[0] - coefficients[0]) <= tolerance &&
          std::ranges::all_of(std::span{constant}.subspan(1), [](T value) { return value == T{}; }),
          "SH zonal convolution with normalized constant");
}

void TestSampling()
{
    std::set<unsigned> strata;
    bool same = true;
    bool hasDifferentSeed = false;
    for (std::uint32_t i = 0; i < 256; ++i)
    {
        const auto a = OwenScrambledSobol<double>(i, 0, 91);
        const auto b = OwenScrambledSobol<double>(i, 0, 91);
        const auto c = OwenScrambledSobol<double>(i, 0, 92);
        if (a.has_value() == false || b.has_value() == false || c.has_value() == false)
        {
            same = false;
            break;
        }
        same = same && *a == *b && *a >= 0 && *a < 1;
        hasDifferentSeed = hasDifferentSeed || *a != *c;
        strata.insert(static_cast<unsigned>(*a * 256));
    }
    Check(same && hasDifferentSeed && strata.size() == 256 &&
          OwenScrambledSobol<double>(0, SobolMaxDimension, 0).has_value() == false,
          "nested Owen permutation preserves dyadic strata");
    const double huge = std::numeric_limits<double>::max();
    Check(MisBalanceWeight(huge, huge) == 0.5 && MisPowerWeight(1.0, 2.0) == 0.2 &&
          MisPowerWeight(0.0, 0.0) == 0.0 && MisBalanceWeight(-1.0, 2.0).has_value() == false,
          "stable two-strategy MIS weights");
    Pcg32 a(11, 3);
    Pcg32 b(11, 3);
    const auto points = PoissonDiskSample2D(a, 1.0, 1.0, 0.12);
    bool separated = points.size() > 10 && points == PoissonDiskSample2D(b, 1.0, 1.0, 0.12);
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        for (std::size_t j = 0; j < i; ++j)
        {
            separated = separated && std::hypot(points[i][0] - points[j][0], points[i][1] - points[j][1]) >= 0.12 - 1e-12;
        }
    }
    Check(separated, "reproducible Poisson-disk blue-noise point set");
}
}

int main()
{
    TestFourier<float>();
    TestFourier<double>();
    TestNd<float>(std::array<std::size_t, 2>{3, 5}, std::array<std::size_t, 2>{8, 1});
    TestNd<double>(std::array<std::size_t, 3>{2, 3, 5}, std::array<std::size_t, 3>{32, 8, 1});
    TestSH<float>();
    TestSH<double>();
    TestSampling();
    if (g_Failures == 0)
    {
        std::puts("Math expansion phase 5 tests passed");
    }
    return g_Failures == 0 ? 0 : 1;
}
