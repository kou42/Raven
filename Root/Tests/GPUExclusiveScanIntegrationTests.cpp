#include "Raven/Renderer/Compute/GPUExclusiveScan.h"
#include "Raven/Renderer/Compute/GPUStreamCompaction.h"
#include "Raven/Renderer/Compute/GPURadixSort.h"
#include "Raven/Renderer/Compute/GPUHistogram.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <thread>

bool LoadComputeTestShader(Raven::RHIBackend backend, const std::string& sourceName,
    const std::string& binaryName, Raven::RHIComputePipelineSpecification& shader);

namespace
{
using namespace Raven;
constexpr std::size_t WordBytes = sizeof(std::uint32_t);

bool Check(bool passed, const char* pLabel)
{
    if (passed == false)
    {
        std::cerr << "[FAIL] Scan: " << pLabel << '\n';
    }
    return passed;
}

bool Submit(RHIComputeCommandEncoder& encoder, RHISceneFrameLifecycle* pFrame,
    const RHIComputeCommandEncoder::FrameRecorder& record)
{
    if (pFrame == nullptr)
    {
        return record(encoder);
    }
    // 既存 GPU テストと同じ Frame の完了経路を使って Ticket を確定させる。
    return encoder.QueueFrame(record) && pFrame->BeginFrame() == RHIFrameResult::Success &&
        pFrame->EndFrame() == RHIFrameResult::Success && pFrame->Present() != RHIFrameResult::FatalError &&
        pFrame->Resize(320, 240);
}

bool Read(const Ref<RHIComputeReadback>& ticket, std::span<const std::uint32_t> expected)
{
    if (ticket == nullptr)
    {
        return false;
    }
    std::vector<std::byte> bytes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    auto status = ticket->Poll(bytes);
    while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = ticket->Poll(bytes);
    }
    return status == RHIComputeReadbackStatus::Ready && bytes.size() == expected.size_bytes() &&
        std::memcmp(bytes.data(), expected.data(), bytes.size()) == 0;
}

std::vector<std::uint32_t> MakeInput(std::uint32_t count, bool shouldWrap)
{
    std::vector<std::uint32_t> input(count);
    for (std::uint32_t index = 0; index < count; ++index)
    {
        input[index] = shouldWrap && index % 3u == 0u ? std::numeric_limits<std::uint32_t>::max() : index % 17u + 1u;
    }
    return input;
}

std::size_t ScratchBytes(std::uint32_t count, std::uint32_t workgroupSize)
{
    std::size_t words = 0;
    while (count > workgroupSize)
    {
        count = 1u + (count - 1u) / workgroupSize;
        words += 2 * count;
    }
    return words * WordBytes;
}

bool VerifyCase(const Ref<GPUComputeResources>& resources, const RHIComputeCapabilities& caps,
    RHISceneFrameLifecycle* pFrame, const RHIComputePipelineSpecification& shader,
    std::uint32_t workgroupSize, std::uint32_t count, bool shouldWrap, bool shouldChain)
{
    const auto values = MakeInput(count, shouldWrap);
    const auto& encoder = resources->GetEncoder();
    Ref<RHIComputeResource> input;
    if (count != 0)
    {
        input = encoder->CreateStorageBuffer(values.size() * WordBytes, values.data());
    }
    auto scan = CreateRef<GPUExclusiveScan>(resources, caps);
    if ((count != 0 && input == nullptr) || scan->Prepare(shader, count, workgroupSize) == false ||
        scan->GetScratchBytes() != ScratchBytes(count, workgroupSize) || scan->PrepareScratch() == false)
    {
        return Check(false, "prepare Scan and confirm required Scratch");
    }

    Ref<GPUExclusiveScan> prefixConsumer;
    Ref<GPUExclusiveScan> totalConsumer;
    if (shouldChain)
    {
        prefixConsumer = CreateRef<GPUExclusiveScan>(resources, caps);
        totalConsumer = CreateRef<GPUExclusiveScan>(resources, caps);
        if (prefixConsumer->Prepare(shader, count, workgroupSize) == false || prefixConsumer->PrepareScratch() == false ||
            totalConsumer->Prepare(shader, 1, workgroupSize) == false || totalConsumer->PrepareScratch() == false)
        {
            return Check(false, "prepare GPU consumers");
        }
    }

    struct Tickets
    {
        Ref<RHIComputeReadback> m_Prefix;
        Ref<RHIComputeReadback> m_Total;
        Ref<RHIComputeReadback> m_PrefixConsumer;
        Ref<RHIComputeReadback> m_TotalConsumer;
    };
    auto tickets = CreateRef<Tickets>();
    const auto record = [scan, input, prefixConsumer, totalConsumer, count, tickets](RHIComputeCommandEncoder& commands)
    {
        if (scan->Record(commands, scan->GetPrefix()) || scan->Record(commands, scan->GetTotal()) ||
            scan->Record(commands, input) == false)
        {
            return false;
        }
        if (prefixConsumer != nullptr && (prefixConsumer->Record(commands, scan->GetPrefix()) == false ||
            totalConsumer->Record(commands, scan->GetTotal()) == false))
        {
            return false;
        }
        if (commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
        {
            return false;
        }
        if (count != 0)
        {
            tickets->m_Prefix = commands.RequestBufferReadback(scan->GetPrefix(), 0, count * WordBytes);
        }
        tickets->m_Total = commands.RequestBufferReadback(scan->GetTotal(), 0, WordBytes);
        if (prefixConsumer != nullptr)
        {
            tickets->m_PrefixConsumer = commands.RequestBufferReadback(prefixConsumer->GetTotal(), 0, WordBytes);
            tickets->m_TotalConsumer = commands.RequestBufferReadback(totalConsumer->GetTotal(), 0, WordBytes);
        }
        return true;
    };
    if (Check(Submit(*encoder, pFrame, record), "record and submit Scan") == false)
    {
        return false;
    }
    std::vector<std::uint32_t> expected(count);
    std::exclusive_scan(values.begin(), values.end(), expected.begin(), 0u);
    const auto total = std::accumulate(values.begin(), values.end(), 0u);
    const auto prefixTotal = std::accumulate(expected.begin(), expected.end(), 0u);
    const bool passed = (count == 0 || Read(tickets->m_Prefix, expected)) &&
        Read(tickets->m_Total, std::span(&total, 1)) &&
        (shouldChain == false || (Read(tickets->m_PrefixConsumer, std::span(&prefixTotal, 1)) &&
            Read(tickets->m_TotalConsumer, std::span(&total, 1))));
    if (passed == false)
    {
        std::cerr << "[FAIL] Scan comparison count=" << count << " workgroup=" << workgroupSize << '\n';
    }
    return passed;
}

bool Measure(const Ref<GPUComputeResources>& resources, const RHIComputeCapabilities& caps,
    RHISceneFrameLifecycle* pFrame, const char* pBackend, const RHIComputePipelineSpecification& shader,
    std::uint32_t workgroupSize, std::uint32_t count)
{
    const auto values = MakeInput(count, false);
    const auto& encoder = resources->GetEncoder();
    const auto input = encoder->CreateStorageBuffer(values.size() * WordBytes, values.data());
    auto scan = CreateRef<GPUExclusiveScan>(resources, caps);
    if (input == nullptr || scan->Prepare(shader, count, workgroupSize) == false)
    {
        return Check(false, "prepare benchmark");
    }
    constexpr std::size_t WarmupCount = 3;
    std::array<double, 12> samples{};
    const auto prior = encoder->GetStatistics();
    for (std::size_t index = 0; index < samples.size() + WarmupCount; ++index)
    {
        auto timestamp = CreateRef<Ref<RHIComputeTimestamp>>();
        const auto record = [scan, input, timestamp](RHIComputeCommandEncoder& commands)
        {
            return commands.MeasureGpuWork([&](RHIComputeCommandEncoder& measured)
            {
                return scan->Record(measured, input);
            }, *timestamp);
        };
        if (scan->PrepareScratch() == false || Submit(*encoder, pFrame, record) == false || *timestamp == nullptr)
        {
            return Check(false, "record Scan benchmark and timestamp");
        }
        double nanoseconds = 0.0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto status = (*timestamp)->Poll(nanoseconds);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = (*timestamp)->Poll(nanoseconds);
        }
        if (Check(status == RHIComputeReadbackStatus::Ready, "Scan timestamp completes") == false)
        {
            return false;
        }
        if (index >= WarmupCount)
        {
            samples[index - WarmupCount] = nanoseconds / 1000.0;
        }
    }
    std::ranges::sort(samples);
    std::cout << pBackend << " scan count=" << count << " workgroup=" << workgroupSize
        << " gpuMedianUs=" << (samples[5] + samples[6]) / 2.0 << " gpuP95Us=" << samples.back()
        << " scratchBytes=" << scan->GetScratchBytes() << '\n';
    return Check(encoder->GetStatistics().Readbacks == prior.Readbacks, "benchmark uses no result readback");
}
} // namespace

bool RunScanCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    const auto encoder = device.CreateComputeCommandEncoder();
    if (Check(encoder != nullptr, "Compute encoder") == false)
    {
        return false;
    }
    const auto caps = device.QueryComputeCapabilities();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    unsigned testedSizes = 0;
    for (const auto workgroupSize : {64u, 128u, 256u})
    {
        if (workgroupSize > caps.MaxInvocations || workgroupSize > caps.MaxLocalSize[0])
        {
            std::cout << pBackend << " scan workgroup=" << workgroupSize << " unsupported\n";
            continue;
        }
        RHIComputePipelineSpecification shader;
        const auto suffix = std::to_string(workgroupSize);
        if (Check(LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-" + suffix, shader), "Scan shader") == false)
        {
            return false;
        }
        if (device.GetBackend() == RHIBackend::OpenGL)
        {
            const auto versionEnd = shader.OpenGLSource.find('\n');
            if (versionEnd == std::string::npos)
            {
                return Check(false, "Scan GLSL version");
            }
            shader.OpenGLSource.insert(versionEnd + 1, "#define SCAN_WORKGROUP_SIZE " + suffix + "\n");
        }
        for (const auto count : {0u, 1u, workgroupSize - 1, workgroupSize, workgroupSize + 1,
            workgroupSize * workgroupSize + 1, 1048576u})
        {
            if (VerifyCase(resources, caps, pFrame, shader, workgroupSize, count, false, count == workgroupSize + 1) == false)
            {
                return false;
            }
        }
        auto limited = caps;
        limited.MaxGroups[0] = std::min(2u, caps.MaxGroups[0]);
        if (VerifyCase(resources, limited, pFrame, shader, workgroupSize, workgroupSize * 5 + 1, true, false) == false ||
            Measure(resources, caps, pFrame, pBackend, shader, workgroupSize, 4097) == false ||
            Measure(resources, caps, pFrame, pBackend, shader, workgroupSize, 1048576) == false)
        {
            return false;
        }
        ++testedSizes;
    }
    std::cout << pBackend << " scan correctnessCases=" << testedSizes * 8 << " workgroupSizes=" << testedSizes << '\n';
    return Check(testedSizes != 0 && encoder->GetStatistics().Pipelines == testedSizes, "one pipeline per workgroup size");
}

bool RunCompactionCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    const auto encoder = device.CreateComputeCommandEncoder();
    RHIComputePipelineSpecification shader;
    RHIComputePipelineSpecification scanShader;
    if (Check(encoder != nullptr && LoadComputeTestShader(device.GetBackend(), "StreamCompaction", "StreamCompaction", shader) &&
        LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-64", scanShader), "Compaction shaders") == false)
    {
        return false;
    }
    auto caps = device.QueryComputeCapabilities();
    // Group 上限を下げ、同じ Group が複数区間を処理する経路を実機で通す。
    caps.MaxGroups[0] = std::min(2u, caps.MaxGroups[0]);
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    struct Case
    {
        std::uint32_t m_Count;
        std::uint32_t m_Capacity;
        std::uint32_t m_Period;
        std::uint32_t m_ActivePerPeriod;
    };
    const Case cases[] = {
        {0, 0, 1, 0}, {1, 1, 1, 1}, {65, 65, 1, 1}, {257, 257, 1, 0}, {4097, 4097, 17, 1},
        {513, 513, 5, 4}, {513, 7, 5, 4}, {513, 0, 1, 1}
    };
    for (const auto& test : cases)
    {
        std::vector<std::uint32_t> flags(test.m_Count);
        std::vector<std::uint32_t> expected;
        for (std::uint32_t index = 0; index < test.m_Count; ++index)
        {
            if (index % test.m_Period < test.m_ActivePerPeriod)
            {
                flags[index] = index % 2u == 0u ? 2u : 0xffffffffu;
                expected.push_back(index);
            }
        }
        const auto total = static_cast<std::uint32_t>(expected.size());
        expected.resize(std::min(total, test.m_Capacity));
        const auto written = static_cast<std::uint32_t>(expected.size());
        const auto indexSum = std::accumulate(expected.begin(), expected.end(), 0u);
        Ref<RHIComputeResource> input;
        if (test.m_Count != 0)
        {
            input = encoder->CreateStorageBuffer(flags.size() * WordBytes, flags.data());
        }
        auto compaction = CreateRef<GPUStreamCompaction>(resources, caps);
        auto consumeCount = CreateRef<GPUExclusiveScan>(resources, caps);
        auto consumeIndices = CreateRef<GPUExclusiveScan>(resources, caps);
        if (Check((test.m_Count == 0 || input != nullptr) &&
            compaction->Prepare(shader, scanShader, test.m_Count, test.m_Capacity, 64) && compaction->PrepareScratch() &&
            consumeCount->Prepare(scanShader, 1, 64) && consumeCount->PrepareScratch() &&
            consumeIndices->Prepare(scanShader, written, 64) && consumeIndices->PrepareScratch(),
            "prepare Compaction and GPU consumers") == false)
        {
            return false;
        }
        struct Tickets
        {
            Ref<RHIComputeReadback> m_Indices;
            Ref<RHIComputeReadback> m_Total;
            Ref<RHIComputeReadback> m_Written;
            Ref<RHIComputeReadback> m_IndexSum;
        };
        auto tickets = CreateRef<Tickets>();
        const auto record = [compaction, consumeCount, consumeIndices, input, written, tickets](RHIComputeCommandEncoder& commands)
        {
            if (compaction->Record(commands, compaction->GetIndices()) ||
                compaction->Record(commands, input) == false ||
                consumeCount->Record(commands, compaction->GetWrittenCount()) == false ||
                consumeIndices->Record(commands, written == 0 ? nullptr : compaction->GetIndices()) == false ||
                commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
            {
                return false;
            }
            if (written != 0)
            {
                tickets->m_Indices = commands.RequestBufferReadback(compaction->GetIndices(), 0, written * WordBytes);
            }
            tickets->m_Total = commands.RequestBufferReadback(compaction->GetTotalCount(), 0, WordBytes);
            tickets->m_Written = commands.RequestBufferReadback(consumeCount->GetTotal(), 0, WordBytes);
            tickets->m_IndexSum = commands.RequestBufferReadback(consumeIndices->GetTotal(), 0, WordBytes);
            return true;
        };
        if (Check(Submit(*encoder, pFrame, record) &&
            (written == 0 || Read(tickets->m_Indices, expected)) &&
            Read(tickets->m_Total, std::span(&total, 1)) &&
            Read(tickets->m_Written, std::span(&written, 1)) &&
            Read(tickets->m_IndexSum, std::span(&indexSum, 1)), "stable Compaction and GPU consumer results") == false)
        {
            std::cerr << " input=" << test.m_Count << " capacity=" << test.m_Capacity << '\n';
            return false;
        }
    }
    std::cout << pBackend << " compaction cases=" << std::size(cases) << '\n';
    return Check(encoder->GetStatistics().Pipelines == 2, "reuse Scan and Compaction pipelines");
}

namespace
{
std::uint64_t EstimateRadixTraffic(std::uint32_t count, std::uint32_t bits)
{
    std::uint64_t histogram = ((static_cast<std::uint64_t>(count) + 63) / 64) * (std::uint64_t{1} << bits);
    // Histogram: Key 読み取り＋集計表書き込み。Scatter: Key・Pair・オフセット読み取り＋Pair 書き込み。
    std::uint64_t perDigit = 28ull * count + 4 * histogram;
    for (;;)
    {
        const auto blocks = (histogram + 63) / 64;
        perDigit += 8 * histogram + 4 * blocks;
        if (blocks == 1)
        {
            break;
        }
        perDigit += 12 * histogram; // Prefix 読み書きと上位オフセット読み取り。
        histogram = blocks;
    }
    return perDigit * (32u / bits);
}

bool MeasureRadix(const Ref<GPUComputeResources>& resources, const RHIComputeCapabilities& caps,
    RHISceneFrameLifecycle* pFrame, const char* pBackend, const RHIComputePipelineSpecification& shader,
    const RHIComputePipelineSpecification& scanShader, std::uint32_t bits, std::uint32_t count)
{
    std::mt19937 random(7305);
    std::vector<GPURadixPair> pairs(count);
    for (std::uint32_t index = 0; index < count; ++index)
    {
        pairs[index] = {static_cast<std::uint32_t>(random()), index};
    }
    const auto& encoder = resources->GetEncoder();
    const auto input = encoder->CreateStorageBuffer(pairs.size() * sizeof(GPURadixPair), pairs.data());
    auto sort = CreateRef<GPURadixSort>(resources, caps);
    if (input == nullptr || sort->Prepare(shader, scanShader, count, bits) == false)
    {
        return Check(false, "prepare Radix benchmark");
    }
    const auto initial = encoder->GetStatistics();
    std::array<double, 8> samples{};
    constexpr std::size_t WarmupCount = 3;
    for (std::size_t sample = 0; sample < samples.size() + WarmupCount; ++sample)
    {
        auto timestamp = CreateRef<Ref<RHIComputeTimestamp>>();
        const auto record = [sort, input, timestamp](RHIComputeCommandEncoder& commands)
        {
            return commands.MeasureGpuWork([&](RHIComputeCommandEncoder& measured)
            {
                return sort->Record(measured, input);
            }, *timestamp);
        };
        if (sort->PrepareScratch() == false || Submit(*encoder, pFrame, record) == false || *timestamp == nullptr)
        {
            return Check(false, "record Radix benchmark");
        }
        double nanoseconds = 0.0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto status = (*timestamp)->Poll(nanoseconds);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = (*timestamp)->Poll(nanoseconds);
        }
        if (Check(status == RHIComputeReadbackStatus::Ready, "Radix timestamp completes") == false)
        {
            return false;
        }
        if (sample >= WarmupCount)
        {
            samples[sample - WarmupCount] = nanoseconds / 1000.0;
        }
    }
    std::ranges::sort(samples);
    const auto traffic = EstimateRadixTraffic(count, bits);
    const auto median = (samples[3] + samples[4]) / 2.0;
    std::cout << pBackend << " radix count=" << count << " bits=" << bits << " passes=" << 32u / bits
        << " scratchBytes=" << sort->GetScratchBytes() << " estimatedBytes=" << traffic
        << " gpuMedianUs=" << median << " gpuP95Us=" << samples.back()
        << " estimatedGBps=" << (median > 0.0 ? static_cast<double>(traffic) / (median * 1000.0) : 0.0) << '\n';
    return Check(encoder->GetStatistics().Readbacks == initial.Readbacks, "Radix benchmark uses no result readback");
}
} // namespace

bool RunRadixCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    const auto encoder = device.CreateComputeCommandEncoder();
    RHIComputePipelineSpecification shader;
    RHIComputePipelineSpecification scanShader;
    if (Check(encoder != nullptr && LoadComputeTestShader(device.GetBackend(), "RadixSort", "RadixSort", shader) &&
        LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-64", scanShader), "Radix shaders") == false)
    {
        return false;
    }
    const auto caps = device.QueryComputeCapabilities();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    for (const auto bits : {2u, 4u})
    {
        const std::uint32_t counts[] = {0, 1, 63, 64, 65, 257, 4097, 65537};
        for (std::size_t scenario = 0; scenario < std::size(counts); ++scenario)
        {
            const auto count = counts[scenario];
            std::mt19937 random(7305);
            std::vector<GPURadixPair> pairs(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                std::uint32_t key = static_cast<std::uint32_t>(random());
                switch (scenario)
                {
                case 1:
                case 2: key = 0xffffffffu; break;
                case 3: key = count - index; break;
                case 4:
                case 5: key %= 7u; break;
                default: break;
                }
                // Value は順位の決定に使わない。逆順の Value により Key 同値時の安定性を検証する。
                pairs[index] = {key, count - 1u - index};
            }
            Ref<RHIComputeResource> input;
            if (count != 0)
            {
                input = encoder->CreateStorageBuffer(pairs.size() * sizeof(GPURadixPair), pairs.data());
            }
            auto limits = caps;
            if (scenario == 5)
            {
                limits.MaxGroups[0] = std::min(2u, limits.MaxGroups[0]);
            }
            auto sort = CreateRef<GPURadixSort>(resources, limits);
            if (Check((count == 0 || input != nullptr) && sort->Prepare(shader, scanShader, count, bits) &&
                sort->PrepareScratch(), "prepare Radix case") == false)
            {
                return false;
            }
            Ref<GPURadixSort> consumer;
            if (scenario == 5)
            {
                consumer = CreateRef<GPURadixSort>(resources, limits);
                if (Check(consumer->Prepare(shader, scanShader, count, bits) && consumer->PrepareScratch(),
                    "prepare GPU consumer") == false)
                {
                    return false;
                }
            }
            auto ticket = CreateRef<Ref<RHIComputeReadback>>();
            const auto record = [sort, consumer, input, ticket, count](RHIComputeCommandEncoder& commands)
            {
                if (sort->Record(commands, sort->GetResult()) || sort->Record(commands, input) == false)
                {
                    return false;
                }
                if (count == 0)
                {
                    return true;
                }
                if ((consumer != nullptr && consumer->Record(commands, sort->GetResult()) == false) ||
                    commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                const auto& result = consumer != nullptr ? consumer->GetResult() : sort->GetResult();
                *ticket = commands.RequestBufferReadback(result, 0, count * sizeof(GPURadixPair));
                return *ticket != nullptr;
            };
            const auto dispatches = encoder->GetStatistics().Dispatches;
            if (Check(Submit(*encoder, pFrame, record), "record Radix case") == false)
            {
                return false;
            }
            if (count == 0)
            {
                if (Check(encoder->GetStatistics().Dispatches == dispatches, "empty sort records no dispatch") == false)
                {
                    return false;
                }
                continue;
            }
            std::stable_sort(pairs.begin(), pairs.end(), [](const auto& left, const auto& right)
            {
                return left.m_Key < right.m_Key;
            });
            std::vector<std::uint32_t> expected;
            expected.reserve(pairs.size() * 2);
            for (const auto& pair : pairs)
            {
                expected.push_back(pair.m_Key);
                expected.push_back(pair.m_Value);
            }
            if (Check(Read(*ticket, expected), "Radix Key, Value and stable order") == false)
            {
                std::cerr << " count=" << count << " bits=" << bits << '\n';
                return false;
            }
        }
        if (MeasureRadix(resources, caps, pFrame, pBackend, shader, scanShader, bits, 4097) == false ||
            MeasureRadix(resources, caps, pFrame, pBackend, shader, scanShader, bits, 262145) == false)
        {
            return false;
        }
    }
    std::cout << pBackend << " radix correctnessCases=16\n";
    return Check(encoder->GetStatistics().Pipelines == 2, "reuse Scan and Radix pipelines");
}

namespace
{
bool MeasureHistogram(const Ref<GPUComputeResources>& resources, const RHIComputeCapabilities& caps,
    RHISceneFrameLifecycle* pFrame, const char* pBackend, const RHIComputePipelineSpecification& shader,
    GPUHistogramMode mode, bool isSkewed)
{
    constexpr std::uint32_t BinCount = 256;
    constexpr std::uint32_t ElementCount = 524288;
    std::vector<std::uint32_t> values(ElementCount);
    for (std::uint32_t index = 0; index < ElementCount; ++index)
    {
        values[index] = isSkewed ? 7u : index % BinCount;
    }
    const auto& encoder = resources->GetEncoder();
    const auto input = encoder->CreateStorageBuffer(values.size() * WordBytes, values.data());
    auto histogram = CreateRef<GPUHistogram>(resources, caps);
    if (Check(input != nullptr && histogram->Prepare(shader, ElementCount, BinCount, mode), "prepare Histogram benchmark") == false)
    {
        return false;
    }
    const auto initial = encoder->GetStatistics();
    std::array<double, 8> samples{};
    constexpr std::size_t WarmupCount = 3;
    for (std::size_t sample = 0; sample < samples.size() + WarmupCount; ++sample)
    {
        auto timestamp = CreateRef<Ref<RHIComputeTimestamp>>();
        const auto record = [histogram, input, timestamp](RHIComputeCommandEncoder& commands)
        {
            return commands.MeasureGpuWork([&](RHIComputeCommandEncoder& measured)
            {
                return histogram->Record(measured, input);
            }, *timestamp);
        };
        if (Check(Submit(*encoder, pFrame, record) && *timestamp != nullptr, "record Histogram benchmark") == false)
        {
            return false;
        }
        double nanoseconds = 0.0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto status = (*timestamp)->Poll(nanoseconds);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = (*timestamp)->Poll(nanoseconds);
        }
        if (Check(status == RHIComputeReadbackStatus::Ready, "Histogram timestamp completes") == false)
        {
            return false;
        }
        if (sample >= WarmupCount)
        {
            samples[sample - WarmupCount] = nanoseconds / 1000.0;
        }
    }
    std::ranges::sort(samples);
    std::cout << pBackend << " histogram count=" << ElementCount << " bins=" << BinCount
        << " mode=" << (mode == GPUHistogramMode::GlobalAtomic ? "global" : "workgroup")
        << " distribution=" << (isSkewed ? "skewed" : "uniform")
        << " gpuMedianUs=" << (samples[3] + samples[4]) / 2.0 << " gpuP95Us=" << samples.back() << '\n';
    return Check(encoder->GetStatistics().Readbacks == initial.Readbacks, "Histogram benchmark uses no result readback");
}
} // namespace

bool RunHistogramCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    const auto encoder = device.CreateComputeCommandEncoder();
    RHIComputePipelineSpecification shader;
    RHIComputePipelineSpecification scanShader;
    if (Check(encoder != nullptr && LoadComputeTestShader(device.GetBackend(), "Histogram", "Histogram", shader) &&
        LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-64", scanShader), "Histogram shaders") == false)
    {
        return false;
    }
    const auto caps = device.QueryComputeCapabilities();
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    auto limited = caps;
    limited.MaxGroups[0] = std::min(2u, caps.MaxGroups[0]);
    GPUHistogram invalid(resources, caps);
    if (Check(invalid.Prepare(shader, 1, 0, GPUHistogramMode::GlobalAtomic) == false &&
        invalid.Prepare(shader, 1, 257, GPUHistogramMode::Workgroup) == false, "reject invalid Bin counts") == false)
    {
        return false;
    }
    struct Case
    {
        std::uint32_t m_Bins;
        std::vector<std::uint32_t> m_Values;
    };
    const Case cases[] = {
        {256, {}}, {1, {0, 1, 0xffffffffu, 0}}, {17, std::vector<std::uint32_t>(67, 0xffffffffu)},
        {65, std::vector<std::uint32_t>(513, 64)}, {256, std::vector<std::uint32_t>(8193, 192)},
        {8, {0, 0, 0, 0, 2, 2, 7, 7, 8, 9, 0xffffffffu}}
    };
    for (const auto mode : {GPUHistogramMode::GlobalAtomic, GPUHistogramMode::Workgroup})
    {
        for (const auto& test : cases)
        {
            const auto count = static_cast<std::uint32_t>(test.m_Values.size());
            auto histogram = CreateRef<GPUHistogram>(resources, limited);
            auto consumer = CreateRef<GPUExclusiveScan>(resources, limited);
            Ref<RHIComputeResource> input;
            if (count != 0)
            {
                input = encoder->CreateStorageBuffer(count * WordBytes, test.m_Values.data());
            }
            if (Check((count == 0 || input != nullptr) && histogram->Prepare(shader, count, test.m_Bins, mode) &&
                consumer->Prepare(scanShader, test.m_Bins, 64) && consumer->PrepareScratch(), "prepare Histogram case") == false)
            {
                return false;
            }
            std::vector<std::uint32_t> expected(test.m_Bins + 1);
            for (const auto value : test.m_Values)
            {
                if (value < test.m_Bins)
                {
                    ++expected[value];
                    ++expected.back();
                }
            }
            auto tickets = CreateRef<std::array<Ref<RHIComputeReadback>, 2>>();
            const auto record = [histogram, consumer, input, tickets, bytes = expected.size() * WordBytes](
                RHIComputeCommandEncoder& commands)
            {
                // 同じ計画を2回記録し、2回目に Bin が初期化されることも確認する。
                if (histogram->Record(commands, histogram->GetResult()) || histogram->Record(commands, input) == false ||
                    histogram->Record(commands, input) == false ||
                    consumer->Record(commands, histogram->GetResult()) == false ||
                    commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                (*tickets)[0] = commands.RequestBufferReadback(histogram->GetResult(), 0, bytes);
                (*tickets)[1] = commands.RequestBufferReadback(consumer->GetTotal(), 0, WordBytes);
                return (*tickets)[0] != nullptr && (*tickets)[1] != nullptr;
            };
            if (Check(Submit(*encoder, pFrame, record) && Read((*tickets)[0], expected) &&
                Read((*tickets)[1], std::span(&expected.back(), 1)), "CPU counts and GPU conservation") == false)
            {
                return false;
            }
        }
        if (MeasureHistogram(resources, caps, pFrame, pBackend, shader, mode, false) == false ||
            MeasureHistogram(resources, caps, pFrame, pBackend, shader, mode, true) == false)
        {
            return false;
        }
    }
    std::cout << pBackend << " histogram correctnessCases=12\n";
    return Check(encoder->GetStatistics().Pipelines == 2, "reuse Histogram and Scan pipelines");
}
