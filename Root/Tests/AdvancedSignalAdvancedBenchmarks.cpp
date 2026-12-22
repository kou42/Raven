#include "Raven/Math/Signal/KaiserFIRDesign.h"
#include "Raven/Math/Signal/EquirippleFIRDesign.h"
#include "Raven/Math/Signal/AdvancedIIRDesign.h"
#include "Raven/Math/Signal/LanczosResampler.h"
#include "Raven/Math/Signal/SpectralEstimation.h"
#include "Raven/Math/Signal/WaveletTransform.h"
#include "Raven/Math/Signal/PartitionedConvolution.h"
#include "Raven/Math/Signal/BatchedFft.h"
#include "Raven/Math/Random/RandomDistribution.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
namespace S = Raven::math::signal;
namespace M = Raven::math;
namespace
{
std::size_t g_Allocations = 0;
using Clock = std::chrono::steady_clock;
} // namespace
void* operator new(std::size_t size)
{
    ++g_Allocations;
    if (void* pMemory = std::malloc(size == 0 ? 1 : size))
    {
        return pMemory;
    }
    throw std::bad_alloc{};
}
void operator delete(void* pMemory) noexcept
{
    std::free(pMemory);
}
void operator delete(void* pMemory, std::size_t) noexcept
{
    std::free(pMemory);
}
namespace
{
template <typename F> bool Measure(const char* pName, std::size_t count, F&& work, bool noAllocation = true)
{
    double checksum = 0;
    if (!work(checksum))
    {
        return false;
    }
    std::array<double, 5> timings{};
    const auto before = g_Allocations;
    for (auto& timing : timings)
    {
        const auto start = Clock::now();
        if (!work(checksum))
        {
            return false;
        }
        timing = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    }
    const auto allocations = g_Allocations - before;
    std::sort(timings.begin(), timings.end());
    std::cout << "SGA benchmark " << pName << " count=" << count << " median_us=" << timings[2]
              << " max_us=" << timings.back() << " allocations=" << allocations << " checksum=" << checksum << '\n';
    return std::isfinite(checksum) && (!noAllocation || allocations == 0);
}
} // namespace
int main()
{
    M::Pcg32 rng(20261224, 860);
    std::vector<double> input(65536);
    for (auto& x : input)
    {
        x = M::SampleNormal<double>(rng);
    }
    bool ok = true;
    ok = Measure(
             "Kaiser", 1,
             [&](double& checksum)
             {
                 const auto design = S::DesignKaiserFIR<double>({});
                 checksum += design.m_Value.m_Coefficients.m_Taps.size();
                 return design.m_Status == S::SignalStatus::Success;
             },
             false) &&
         ok;
    const std::array<S::EquirippleBand, 2> bands{{{0, 5000, 1, 1}, {8000, 24000, 0, 10}}};
    ok = Measure(
             "Remez", 63,
             [&](double& checksum)
             {
                 const auto design = S::DesignEquirippleFIR<double>(48000, 63, bands);
                 checksum += design.m_Value.m_PeakError;
                 return design.m_Status == S::SignalStatus::Success;
             },
             false) &&
         ok;
    S::AdvancedIIRConfig config;
    config.m_Family = S::IIRFamily::Elliptic;
    ok = Measure(
             "Elliptic", 4,
             [&](double& checksum)
             {
                 const auto design = S::DesignAdvancedIIR<double>(config);
                 checksum += design.m_Value.m_StopEdge;
                 return design.m_Status == S::SignalStatus::Success;
             },
             false) &&
         ok;
    auto lanczos = S::LanczosResamplerPlan<double>::Create({48000, 16000}, 16);
    std::vector<double> rate(16000);
    ok = Measure("Lanczos 1/3", 48000,
                 [&](double& checksum)
                 {
                     auto r = lanczos.m_Value.Process(std::span<const double>(input).first(48000), rate);
                     checksum += rate.back();
                     return r.m_Status == S::SignalStatus::Success;
                 }) &&
         ok;
    for (auto n : {256u, 1024u})
    {
        S::WelchConfig c{48000, n, n / 2, M::StftWindow::Hann, false};
        ok = Measure(
                 "Welch", n,
                 [&](double& checksum)
                 {
                     auto r = S::EstimateWelch<double>(input, c);
                     if (r.m_Status != S::SignalStatus::Success)
                     {
                         return false;
                     }
                     checksum += r.m_Value.m_Pxx[4];
                     return true;
                 },
                 false) &&
             ok;
    }
    for (auto n : {256u, 4096u, 65536u})
    {
        std::vector<double> values(n), scratch(n);
        ok = Measure("DWT db4", n,
                     [&](double& checksum)
                     {
                         std::copy_n(input.begin(), n, values.begin());
                         auto r = S::WaveletTransform<double>(values, scratch, S::WaveletKind::Daubechies4, 4);
                         checksum += values[0];
                         return r == S::SignalStatus::Success;
                     }) &&
             ok;
    }
    for (auto m : {33u, 513u, 4095u, 16384u, 65536u})
    {
        std::vector<double> kernel(m);
        for (auto& x : kernel)
        {
            x = M::SampleNormal<double>(rng) / m;
        }
        S::StreamingFFTConvolution<double> convolution;
        if (convolution.Prepare(kernel, 256, S::FFTConvolutionMode::Partitioned) != S::SignalStatus::Success)
        {
            return 1;
        }
        std::vector<double> output(48000 + m - 1);
        const std::size_t frames = 48000;
        ok = Measure("Partitioned M", m,
                     [&](double& checksum)
                     {
                         convolution.Reset();
                         std::size_t consumed = 0, produced = 0;
                         while (consumed < frames)
                         {
                             const auto length = std::min<std::size_t>(256, frames - consumed);
                             const auto r = convolution.Write(std::span<const double>(input).subspan(consumed, length),
                                                              std::span<double>(output).subspan(produced));
                             if (r.m_Status != S::SignalStatus::Success || r.m_ConsumedFrames != length)
                             {
                                 return false;
                             }
                             consumed += r.m_ConsumedFrames;
                             produced += r.m_ProducedFrames;
                         }
                         if (convolution.Finish() != S::SignalStatus::Success)
                         {
                             return false;
                         }
                         const auto tail = convolution.Drain(std::span<double>(output).subspan(produced));
                         checksum += output.back();
                         return tail.m_Status == S::SignalStatus::Completed &&
                                produced + tail.m_ProducedFrames == output.size();
                     }) &&
             ok;
        std::cout << "Partitioned bytes=" << convolution.GetStorageBytes() << '\n';
    }
    for (auto length : {256u, 1024u})
    {
        auto plan = M::FftPlan<float>::Create(length);
        for (auto count : {256u, 4096u})
        {
            std::vector<std::complex<float>> data(static_cast<std::size_t>(length) * count),
                scratch(plan->GetScratchSize());
            for (auto execution : {M::FftExecution::Scalar, M::FftExecution::Simd})
            {
                ok = Measure(execution == M::FftExecution::Scalar ? "Batch scalar" : "Batch SIMD",
                             static_cast<std::size_t>(length) * count,
                             [&](double& checksum)
                             {
                                 std::fill(data.begin(), data.end(), std::complex<float>(.01f, 0));
                                 auto r = S::ExecuteBatchedFft<float>(*plan, data, count, length, scratch,
                                                                      M::FftDirection::Forward, execution);
                                 checksum += data.front().real();
                                 return r == S::SignalStatus::Success;
                             }) &&
                     ok;
            }
        }
    }
    return ok ? 0 : 1;
}
