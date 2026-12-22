#include "Raven/Math/Signal/SignalProcessingPipeline.h"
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
}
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
using Clock = std::chrono::steady_clock;
template <typename TProcessor>
bool Fixed(const char* pName, std::size_t parameter, TProcessor& processor, std::span<const double> input,
           double prepareUs, std::size_t prepareAllocations)
{
    double checksum = 0;
    for (std::size_t i = 0; i < 10000; ++i)
    {
        const auto result = processor.Process(input[i]);
        if (result.m_Status != S::SignalStatus::Success)
        {
            return false;
        }
        checksum += result.m_Value;
    }
    std::array<double, 5> timings{};
    const auto before = g_Allocations;
    for (double& timing : timings)
    {
        processor.Reset();
        const auto start = Clock::now();
        for (double value : input)
        {
            const auto result = processor.Process(value);
            if (result.m_Status != S::SignalStatus::Success)
            {
                return false;
            }
            checksum += result.m_Value;
        }
        timing = std::chrono::duration<double, std::nano>(Clock::now() - start).count() / input.size();
    }
    const auto allocations = g_Allocations - before;
    std::sort(timings.begin(), timings.end());
    std::cout << pName << " size=" << parameter << " median_ns=" << timings[2] << " max_ns=" << timings.back()
              << " bytes=" << processor.GetStorageBytes() << " setup_us=" << prepareUs
              << " setup_allocations=" << prepareAllocations << " process_allocations=" << allocations
              << " checksum=" << checksum << '\n';
    return allocations == 0 && std::isfinite(checksum);
}
template <typename TProcessor, typename TWrite>
bool Rate(const char* pName, TProcessor& processor, TWrite&& write, std::span<const double> input,
          std::size_t outputFrames, std::size_t channels, std::size_t block, std::size_t l, std::size_t m,
          double setupUs, std::size_t setupAllocations)
{
    std::vector<double> output(outputFrames * channels);
    const auto frames = input.size() / channels;
    double checksum = 0;
    std::array<double, 5> timings{};
    std::size_t allocations = 0;
    for (int run = -1; run < 5; ++run)
    {
        processor.Reset();
        std::size_t consumed = 0;
        std::size_t produced = 0;
        const auto limit = run < 0 ? std::min(frames, block * 10) : frames;
        const auto before = g_Allocations;
        const auto start = Clock::now();
        while (consumed < limit)
        {
            const auto length = std::min(block, limit - consumed);
            const auto result = write(input.subspan(consumed * channels, length * channels),
                                      std::span<double>(output).subspan(produced * channels));
            if (result.m_Status != S::SignalStatus::Success || result.m_ConsumedFrames != length)
            {
                return false;
            }
            consumed += result.m_ConsumedFrames;
            produced += result.m_ProducedFrames;
        }
        if (processor.Finish() != S::SignalStatus::Success)
        {
            return false;
        }
        const auto tail = processor.Drain(std::span<double>(output).subspan(produced * channels));
        produced += tail.m_ProducedFrames;
        if (tail.m_Status != S::SignalStatus::Completed)
        {
            return false;
        }
        const double elapsed = std::chrono::duration<double, std::nano>(Clock::now() - start).count();
        allocations += g_Allocations - before;
        if (run >= 0)
        {
            if (produced != outputFrames)
            {
                return false;
            }
            timings[run] = elapsed / frames;
        }
        checksum += output[produced * channels - 1];
    }
    std::sort(timings.begin(), timings.end());
    std::cout << pName << " ratio=" << l << '/' << m << " channels=" << channels << " block=" << block
              << " median_ns_input=" << timings[2] << " max_ns_input=" << timings.back()
              << " median_ns_output=" << timings[2] * frames / outputFrames << " output_frames=" << outputFrames
              << " bytes=" << processor.GetStorageBytes() << " setup_us=" << setupUs
              << " setup_allocations=" << setupAllocations << " process_allocations=" << allocations
              << " checksum=" << checksum << '\n';
    return allocations == 0 && std::isfinite(checksum);
}
} // namespace
int main()
{
    M::Pcg32 rng(20261223, 706);
    std::vector<double> input(100000);
    for (auto& value : input)
    {
        value = M::SampleNormal<double>(rng);
    }
    bool ok = true;
    for (std::size_t taps : {33u, 129u, 513u, 4095u})
    {
        S::FIRDesignConfig config;
        config.m_TapCount = taps;
        const auto before = g_Allocations;
        const auto start = Clock::now();
        auto design = S::DesignFIR<double>(config);
        S::FIRFilter<double> filter;
        if (design.m_Status != S::SignalStatus::Success ||
            filter.Prepare(design.m_Value.m_Taps) != S::SignalStatus::Success)
        {
            return 1;
        }
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        ok = Fixed("FIR", taps, filter, input, us, g_Allocations - before) && ok;
    }
    for (std::size_t sections : {1u, 2u, 4u})
    {
        const auto before = g_Allocations;
        const auto start = Clock::now();
        auto design = S::DesignButterworth<double>({48000, 4000, sections * 2, S::FilterKind::LowPass});
        S::SOSFilter<double> filter;
        if (design.m_Status != S::SignalStatus::Success || filter.Prepare(design.m_Value) != S::SignalStatus::Success)
        {
            return 1;
        }
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        ok = Fixed("SOS", sections, filter, input, us, g_Allocations - before) && ok;
    }
    for (const auto config : {S::RationalResamplerConfig{48000, 16000}, S::RationalResamplerConfig{32000, 48000},
                              S::RationalResamplerConfig{48000, 44100}, S::RationalResamplerConfig{44100, 48000}})
    {
        for (std::size_t channels : {1u, 2u})
        {
            for (std::size_t block : {1u, 64u, 256u, 1024u, 4096u})
            {
                // 全 rate 比は代表 block 256 で計測し、1/3 の rate で block サイズの感度を調べます。
                if (config.m_OutputRate != 16000 && block != 256)
                {
                    continue;
                }
                const auto before = g_Allocations;
                const auto start = Clock::now();
                const auto plan = S::RationalResamplerPlan<double>::Create(config);
                S::StreamingResampler<double> stream;
                if (plan.m_Status != S::SignalStatus::Success ||
                    stream.Prepare(plan.m_Value, channels) != S::SignalStatus::Success)
                {
                    return 1;
                }
                const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
                ok = Rate(
                         "Resampler", stream, [&](auto x, auto y) { return stream.Write(x, y); },
                         std::span<const double>(input).first(48000 * channels),
                         plan.m_Value.GetOutputCount(48000).m_Value, channels, block, plan.m_Value.GetL(),
                         plan.m_Value.GetM(), us, g_Allocations - before) &&
                     ok;
            }
        }
    }
    for (bool useIIR : {false, true})
    {
        const auto before = g_Allocations;
        const auto start = Clock::now();
        S::SignalProcessingPipeline<double> pipeline;
        S::SignalPipelineConfig config;
        config.m_UseIIR = useIIR;
        if (pipeline.Prepare(config) != S::SignalStatus::Success)
        {
            return 1;
        }
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        ok = Rate(
                 useIIR ? "PipelineSOS" : "PipelineFIR", pipeline,
                 [&](auto x, auto y) { return pipeline.Process(x, y); }, std::span<const double>(input).first(96000),
                 16000, 2, 256, 1, 3, us, g_Allocations - before) &&
             ok;
    }
    return ok ? 0 : 1;
}
