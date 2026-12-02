#include "Raven/Renderer/Compute/GPUExclusiveScan.h"
#include "Raven/Renderer/Compute/GPUStreamCompaction.h"
#include "Raven/Renderer/Compute/GPURadixSort.h"
#include "Raven/Renderer/Compute/GPUHistogram.h"
#include "Raven/Renderer/Compute/GPUUniformGrid.h"
#include "Raven/Renderer/Compute/GPUIndirectArguments.h"
#include "Raven/Physics/Fluid/GPUSPH.h"
#include "Raven/Physics/Fluid/SceneFluidSimulation.h"
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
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

bool MeasureComputeBenchmark(RHIComputeCommandEncoder& encoder, RHISceneFrameLifecycle* pFrame,
    const std::string& label, std::size_t scratchBytes, std::uint64_t estimatedBytes,
    const std::function<bool()>& prepare, const RHIComputeCommandEncoder::FrameRecorder& work)
{
    constexpr std::size_t Warmups = 3;
    constexpr std::size_t Samples = 12;
    std::array<double, Samples> gpuUs{};
    std::array<double, Samples> cpuUs{};
    auto initial = encoder.GetStatistics();
    for (std::size_t index = 0; index < Warmups + Samples; ++index)
    {
        if (index == Warmups)
        {
            initial = encoder.GetStatistics();
        }
        auto timestamp = CreateRef<Ref<RHIComputeTimestamp>>();
        auto cpu = CreateRef<double>(0.0);
        const auto record = [work, timestamp, cpu](RHIComputeCommandEncoder& commands)
        {
            return commands.MeasureGpuWork([&](RHIComputeCommandEncoder& measured)
            {
                // Scratch 準備・Timestamp 設定・Frame Submit と待機を CPU 記録時間から除く。
                const auto start = std::chrono::steady_clock::now();
                const bool isRecorded = work(measured);
                *cpu = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
                return isRecorded;
            }, *timestamp);
        };
        if ((prepare && prepare() == false) || Submit(encoder, pFrame, record) == false || *timestamp == nullptr)
        {
            return Check(false, "record benchmark and timestamp");
        }
        double nanoseconds = 0.0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto status = (*timestamp)->Poll(nanoseconds);
        while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            status = (*timestamp)->Poll(nanoseconds);
        }
        if (Check(status == RHIComputeReadbackStatus::Ready, "benchmark timestamp completes") == false)
        {
            return false;
        }
        if (index >= Warmups)
        {
            gpuUs[index - Warmups] = nanoseconds / 1000.0;
            cpuUs[index - Warmups] = *cpu;
        }
    }
    std::ranges::sort(gpuUs);
    std::ranges::sort(cpuUs);
    const auto stats = encoder.GetStatistics();
    const auto gpuMedian = (gpuUs[Samples / 2 - 1] + gpuUs[Samples / 2]) / 2.0;
    std::cout << "compute_benchmark " << label << " samples=" << Samples << " warmups=" << Warmups
        << " gpuMedianUs=" << gpuMedian << " gpuP95Us=" << gpuUs.back()
        << " cpuMedianUs=" << (cpuUs[Samples / 2 - 1] + cpuUs[Samples / 2]) / 2.0
        << " cpuP95Us=" << cpuUs.back()
        << " dispatches=" << stats.Dispatches - initial.Dispatches
        << " barriers=" << stats.BarrierCalls - initial.BarrierCalls
        << " readbackBytes=" << stats.ReadbackBytes - initial.ReadbackBytes
        << " allocationBytes=" << stats.BufferBytes - initial.BufferBytes
        << " scratchBytes=" << scratchBytes << " estimatedBytes=" << estimatedBytes << '\n';
    return Check(stats.Readbacks == initial.Readbacks && stats.ReadbackBytes == initial.ReadbackBytes &&
        stats.BufferBytes == initial.BufferBytes &&
        stats.Dispatches > initial.Dispatches && stats.BarrierCalls > initial.BarrierCalls,
        "benchmark counters without result readback or buffer allocation");
}

std::uint64_t EstimateScanTraffic(std::uint64_t count, std::uint32_t workgroupSize)
{
    std::uint64_t words = 0;
    for (;;)
    {
        const auto blocks = (count + workgroupSize - 1u) / workgroupSize;
        words += 2 * count + blocks;
        if (blocks == 1)
        {
            return words * WordBytes;
        }
        // Prefix 読み書きと上位オフセット読み取り。
        words += 3 * count;
        count = blocks;
    }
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
    const std::string label = std::string("backend=") + pBackend + " workload=scan count=" +
        std::to_string(count) + " workgroup=" + std::to_string(workgroupSize);
    return MeasureComputeBenchmark(*encoder, pFrame, label, scan->GetScratchBytes(),
        EstimateScanTraffic(count, workgroupSize),
        [scan] { return scan->PrepareScratch(); },
        [scan, input](auto& commands) { return scan->Record(commands, input); });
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
    const std::uint64_t histogram = ((static_cast<std::uint64_t>(count) + 63) / 64) * (std::uint64_t{1} << bits);
    // Histogram: Key 読み取り＋集計表書き込み。Scatter: Key・Pair・オフセット読み取り＋Pair 書き込み。
    const auto perDigit = 28ull * count + WordBytes * histogram + EstimateScanTraffic(histogram, 64);
    return perDigit * (32u / bits);
}

bool MeasureRadix(const Ref<GPUComputeResources>& resources, const RHIComputeCapabilities& caps,
    RHISceneFrameLifecycle* pFrame, const char* pBackend, const RHIComputePipelineSpecification& shader,
    const RHIComputePipelineSpecification& scanShader, std::uint32_t bits, std::uint32_t count, bool isMask)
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
    const std::string label = std::string("backend=") + pBackend + " workload=radix count=" +
        std::to_string(count) + " radixBits=" + std::to_string(bits) + (isMask ? " variant=mask" : " variant=portable");
    return MeasureComputeBenchmark(*encoder, pFrame, label, sort->GetScratchBytes(), EstimateRadixTraffic(count, bits),
        [sort] { return sort->PrepareScratch(); },
        [sort, input](auto& commands) { return sort->Record(commands, input); });
}
} // namespace

namespace
{
bool RunRadixVariant(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame, bool isMask)
{
    using namespace Raven;
    const auto encoder = device.CreateComputeCommandEncoder();
    RHIComputePipelineSpecification shader;
    RHIComputePipelineSpecification scanShader;
    if (Check(encoder != nullptr && LoadComputeTestShader(device.GetBackend(), "RadixSort",
        isMask ? "RadixSort-Mask" : "RadixSort", shader) &&
        LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-64", scanShader), "Radix shaders") == false)
    {
        return false;
    }
    if (isMask && device.GetBackend() == RHIBackend::OpenGL)
    {
        const auto versionEnd = shader.OpenGLSource.find('\n');
        if (versionEnd == std::string::npos)
        {
            return false;
        }
        shader.OpenGLSource.insert(versionEnd + 1, "#define RAVEN_RADIX_MASK 1\n");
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
        if (MeasureRadix(resources, caps, pFrame, pBackend, shader, scanShader, bits, 4097, isMask) == false ||
            MeasureRadix(resources, caps, pFrame, pBackend, shader, scanShader, bits, 262145, isMask) == false)
        {
            return false;
        }
    }
    std::cout << pBackend << " radix correctnessCases=16 variant=" << (isMask ? "mask" : "portable") << '\n';
    return Check(encoder->GetStatistics().Pipelines == 2, "reuse Scan and Radix pipelines");
}
} // namespace

bool RunRadixCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    const char* pBenchmark = nullptr;
#ifdef _WIN32
    char value[2]{};
    std::size_t length = 0;
    if (getenv_s(&length, value, std::size(value), "RAVEN_RADIX_MASK_BENCHMARK") == 0)
    {
        pBenchmark = value;
    }
#else
    pBenchmark = std::getenv("RAVEN_RADIX_MASK_BENCHMARK");
#endif
    const bool shouldVerifyMask = pBenchmark != nullptr && std::strcmp(pBenchmark, "1") == 0;
    return RunRadixVariant(device, pBackend, pFrame, false) &&
        (shouldVerifyMask == false || RunRadixVariant(device, pBackend, pFrame, true));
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
    const std::string label = std::string("backend=") + pBackend + " workload=histogram count=" +
        std::to_string(ElementCount) + " bins=" + std::to_string(BinCount) +
        (mode == GPUHistogramMode::GlobalAtomic ? " mode=global" : " mode=workgroup") +
        (isSkewed ? " distribution=skewed" : " distribution=uniform");
    return MeasureComputeBenchmark(*encoder, pFrame, label, 0, 0, {},
        [histogram, input](auto& commands) { return histogram->Record(commands, input); });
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

namespace
{
bool LoadGridShaders(RHIBackend backend, GPUGridShaders& shaders)
{
    return LoadComputeTestShader(backend, "UniformGrid", "UniformGrid", shaders.m_Grid) &&
        LoadComputeTestShader(backend, "Scan", "Scan-64", shaders.m_Scan) &&
        LoadComputeTestShader(backend, "RadixSort", "RadixSort", shaders.m_Radix) &&
        LoadComputeTestShader(backend, "StreamCompaction", "StreamCompaction", shaders.m_Compaction);
}

bool ReadGridWords(const Ref<RHIComputeReadback>& ticket, std::span<std::uint32_t> result)
{
    if (ticket == nullptr)
    {
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    std::vector<std::byte> bytes;
    auto status = ticket->Poll(bytes);
    while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        status = ticket->Poll(bytes);
    }
    if (status != RHIComputeReadbackStatus::Ready || result.size_bytes() != bytes.size())
    {
        return false;
    }
    std::memcpy(result.data(), bytes.data(), bytes.size());
    return true;
}

std::uint32_t CpuGridCell(const GPUGridDescription& description, const GPUGridPosition& position)
{
    const std::array coordinates{position.m_X, position.m_Y, position.m_Z};
    RHIComputeExtent cell{};
    for (std::size_t axis = 0; axis < cell.size(); ++axis)
    {
        const float relative = std::floor((coordinates[axis] - description.m_Origin[axis]) / description.m_CellSize);
        if ((relative >= 0.0f && relative < static_cast<float>(description.m_Dimensions[axis])) == false)
        {
            return std::numeric_limits<std::uint32_t>::max();
        }
        cell[axis] = static_cast<std::uint32_t>(relative);
    }
    return (cell[2] * description.m_Dimensions[1] + cell[1]) * description.m_Dimensions[0] + cell[0];
}

bool VerifyGrid(const Ref<GPUComputeResources>& resources, const RHIComputeCapabilities& caps,
    RHISceneFrameLifecycle* pFrame, const GPUGridShaders& shaders, const GPUGridDescription& description,
    std::span<const GPUGridPosition> positions)
{
    const auto& encoder = resources->GetEncoder();
    auto grid = CreateRef<GPUUniformGrid>(resources, caps);
    const auto count = static_cast<std::uint32_t>(positions.size());
    const auto& dims = description.m_Dimensions;
    const auto cells = dims[0] * dims[1] * dims[2];
    const bool isDense = description.m_Storage == GPUGridStorage::Dense;
    Ref<RHIComputeResource> input;
    if (count != 0)
    {
        input = encoder->CreateStorageBuffer(positions.size_bytes(), positions.data());
    }
    if (Check((count == 0 || input != nullptr) && grid->Prepare(shaders, description, count) && grid->PrepareScratch(),
        "prepare Grid") == false)
    {
        return false;
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> expected;
    for (std::uint32_t index = 0; index < count; ++index)
    {
        const auto cell = CpuGridCell(description, positions[index]);
        if (cell != std::numeric_limits<std::uint32_t>::max())
        {
            expected.emplace_back(cell, index);
        }
    }
    std::ranges::sort(expected);
    std::vector<GPUGridRange> expectedRanges;
    std::uint32_t begin = 0;
    for (std::uint32_t cell = 0; cell < cells;)
    {
        if (isDense == false)
        {
            if (begin == expected.size())
            {
                break;
            }
            cell = expected[begin].first;
        }
        auto end = begin;
        while (end < expected.size() && expected[end].first == cell)
        {
            ++end;
        }
        expectedRanges.push_back({cell, begin, end});
        begin = end;
        ++cell;
    }
    const auto rangeCount = static_cast<std::uint32_t>(expectedRanges.size());
    const auto valid = static_cast<std::uint32_t>(expected.size());
    auto tickets = CreateRef<std::array<Ref<RHIComputeReadback>, 4>>();
    const auto record = [grid, input, tickets, rangeCount, valid](RHIComputeCommandEncoder& commands)
    {
        if (grid->Record(commands, input) == false || commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
        {
            return false;
        }
        (*tickets)[0] = commands.RequestBufferReadback(grid->GetRangeCount(), 0, WordBytes);
        (*tickets)[1] = commands.RequestBufferReadback(grid->GetValidCount(), 0, WordBytes);
        if (rangeCount != 0)
        {
            (*tickets)[2] = commands.RequestBufferReadback(grid->GetRanges(), 0, rangeCount * sizeof(GPUGridRange));
        }
        if (valid != 0)
        {
            (*tickets)[3] = commands.RequestBufferReadback(grid->GetIndices(), 0, valid * WordBytes);
        }
        return true;
    };
    std::vector<std::uint32_t> ranges(rangeCount * 3u);
    std::vector<std::uint32_t> indices(valid);
    if (Check(Submit(*encoder, pFrame, record) && Read((*tickets)[0], std::span(&rangeCount, 1)) &&
        Read((*tickets)[1], std::span(&valid, 1)) &&
        (rangeCount == 0 || ReadGridWords((*tickets)[2], ranges)) &&
        (valid == 0 || ReadGridWords((*tickets)[3], indices)), "read Grid counts and output") == false)
    {
        return false;
    }
    for (std::size_t slot = 0; slot < expectedRanges.size(); ++slot)
    {
        const auto& range = expectedRanges[slot];
        if (Check(ranges[slot * 3] == range.m_Cell && ranges[slot * 3 + 1] == range.m_Begin &&
            ranges[slot * 3 + 2] == range.m_End, "Cell Range matches CPU") == false)
        {
            return false;
        }
        std::ranges::sort(indices.begin() + range.m_Begin, indices.begin() + range.m_End);
        for (auto entry = range.m_Begin; entry < range.m_End; ++entry)
        {
            if (Check(indices[entry] == expected[entry].second, "Cell member keeps original index") == false)
            {
                return false;
            }
        }
    }
    // GPU から得た Cell Range を使う近傍問合せを、全点走査と比較する。
    const auto isNear = [&](std::uint32_t left, std::uint32_t right)
    {
        const auto x = positions[left].m_X - positions[right].m_X;
        const auto y = positions[left].m_Y - positions[right].m_Y;
        const auto z = positions[left].m_Z - positions[right].m_Z;
        return x * x + y * y + z * z <= description.m_CellSize * description.m_CellSize * 0.25f;
    };
    const auto coordinates = [&](std::uint32_t cell)
    {
        return std::array{static_cast<int>(cell % dims[0]), static_cast<int>(cell / dims[0] % dims[1]),
            static_cast<int>(cell / dims[0] / dims[1])};
    };
    for (const auto& point : expected)
    {
        std::vector<std::uint32_t> reference;
        std::vector<std::uint32_t> found;
        for (const auto& candidate : expected)
        {
            if (isNear(point.second, candidate.second))
            {
                reference.push_back(candidate.second);
            }
        }
        const auto center = coordinates(point.first);
        for (std::size_t slot = 0; slot < rangeCount; ++slot)
        {
            const auto cell = coordinates(ranges[slot * 3]);
            if (std::abs(cell[0] - center[0]) <= 1 && std::abs(cell[1] - center[1]) <= 1 &&
                std::abs(cell[2] - center[2]) <= 1)
            {
                for (auto entry = ranges[slot * 3 + 1]; entry < ranges[slot * 3 + 2]; ++entry)
                {
                    if (isNear(point.second, indices[entry]))
                    {
                        found.push_back(indices[entry]);
                    }
                }
            }
        }
        std::ranges::sort(reference);
        std::ranges::sort(found);
        if (Check(reference == found, "neighbor set matches brute force") == false)
        {
            return false;
        }
    }
    return true;
}

// SPH と同じ Poly6・距離判定で、共通 Range を通した Density までを計測する。
constexpr auto GridDensityShader = R"(#version 430 core
layout(local_size_x = 64) in;
layout(std430, binding = 0) readonly buffer Positions { vec4 positions[]; };
layout(std430, binding = 1) readonly buffer Ranges { uint ranges[]; };
layout(std430, binding = 2) readonly buffer Indices { uint indices[]; };
layout(std430, binding = 3) readonly buffer Count { uint rangeCount; };
layout(std430, binding = 4) writeonly buffer Density { uint density[]; };
layout(std430, binding = 5) readonly buffer Params { uint parameters[]; };
uint FindRange(uint key)
{
    if (parameters[4] == 0u)
    {
        return key;
    }
    uint lo = 0u;
    uint hi = rangeCount;
    while (lo < hi)
    {
        uint mid = lo + (hi - lo) / 2u;
        if (ranges[mid * 3u] < key) { lo = mid + 1u; }
        else { hi = mid; }
    }
    if (lo < rangeCount && ranges[lo * 3u] == key) { return lo; }
    return rangeCount;
}
void main()
{
    uint point = gl_GlobalInvocationID.x;
    if (point >= parameters[0]) { return; }
    ivec3 dims = ivec3(parameters[1], parameters[2], parameters[3]);
    vec3 position = positions[point].xyz;
    // この固定計測ケースでは原点 -1.5、セル幅 0.5、支持半径 0.25。
    ivec3 center = ivec3(floor((position + vec3(1.5)) * 2.0));
    float sum = 0.0;
    for (int z = -1; z <= 1; ++z)
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        ivec3 cell = center + ivec3(x,y,z);
        if (any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, dims))) { continue; }
        uint key = uint((cell.z * dims.y + cell.y) * dims.x + cell.x);
        uint range = FindRange(key);
        if (range == rangeCount) { continue; }
        uint begin = ranges[range * 3u + 1u];
        uint end = ranges[range * 3u + 2u];
        for (uint index = begin; index < end; ++index)
        {
            vec3 r = position - positions[indices[index]].xyz;
            float distanceSquared = dot(r,r);
            if (distanceSquared <= 0.0625)
            {
                float gap = 0.0625 - distanceSquared;
                sum += uintBitsToFloat(parameters[5]) * gap * gap * gap;
            }
        }
    }
    density[point] = floatBitsToUint(sum);
}
)";

bool CheckGridDensities(std::span<const std::uint32_t> density, std::span<const ph::FluidParticle> cpu)
{
    for (std::size_t index = 0; index < cpu.size(); ++index)
    {
        const auto actual = std::bit_cast<float>(density[index]);
        const auto expected = cpu[index].Density;
        if (Check(std::abs(actual - expected) <= 0.0005f * (1.0f + std::abs(expected)),
            "Grid / SPH density matches CPU") == false)
        {
            return false;
        }
    }
    return true;
}

bool CompareSPHGrid(const Ref<RHIComputeCommandEncoder>& encoder, const RHIComputeCapabilities& caps,
    const GPUGridShaders& shaders)
{
    const auto source = ph::ReadFluidShader("GPUSPH.comp");
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    RHIComputePipelineSpecification shader;
    shader.OpenGLSource = GridDensityShader;
    shader.LocalSize = {64, 1, 1};
    for (std::uint32_t slot = 0; slot < 6; ++slot)
    {
        shader.Layout.push_back({slot, RHIComputeBindingType::StorageBuffer,
            slot == 4 ? RHIComputeAccess::Write : RHIComputeAccess::Read});
    }
    const auto densityPipeline = resources->AcquirePipeline(shader);
    if (Check(densityPipeline != nullptr && source.empty() == false, "SPH / Grid comparison shaders") == false)
    {
        return false;
    }
    ph::SPHSettings settings;
    settings.SmoothingRadius = 0.25f;
    settings.BoundaryEnabled = false;
    const float h3 = 0.25f * 0.25f * 0.25f;
    const float poly6 = 315.0f / (64.0f * math::Pi * (h3 * h3 * h3));
    for (const auto side : {4u, 16u})
    {
        const auto count = side * side * side;
        const auto dimension = side / 4u + 2u;
        std::vector<GPUGridPosition> points;
        std::vector<ph::FluidParticle> particles;
        for (std::uint32_t index = 0; index < count; ++index)
        {
            const auto offset = [](std::uint32_t coordinate) { return static_cast<float>(coordinate) / 8.0f - 0.96875f; };
            const GPUGridPosition point{offset(index % side), offset(index / side % side), offset(index / side / side), 0};
            points.push_back(point);
            ph::FluidParticle particle;
            particle.Position = {point.m_X, point.m_Y, point.m_Z};
            particles.push_back(particle);
        }
        ph::SPHSolver cpu(settings);
        cpu.ComputeDensity(particles);
        const auto input = encoder->CreateStorageBuffer(points.size() * sizeof(GPUGridPosition), points.data());
        const auto density = encoder->CreateStorageBuffer(count * WordBytes, nullptr);
        if (input == nullptr || density == nullptr)
        {
            return false;
        }
        for (std::uint32_t route = 0; route < 4; ++route)
        {
            const bool isExisting = route < 2;
            const bool isSparse = route == 3;
            ph::GPUSPH sph;
            GPUUniformGrid grid(resources, caps);
            const GPUGridDescription description{{-1.5f, -1.5f, -1.5f}, 0.5f, {dimension, dimension, dimension},
                isSparse ? GPUGridStorage::Sparse : GPUGridStorage::Dense};
            const std::uint32_t values[] = {count, dimension, dimension, dimension, isSparse ? 1u : 0u,
                std::bit_cast<std::uint32_t>(poly6)};
            const auto parameters = encoder->CreateStorageBuffer(sizeof(values), values);
            if (isExisting)
            {
                const auto mode = route == 0 ? ph::GPUSPH::Neighborhood::LinkedCell : ph::GPUSPH::Neighborhood::CompactCell;
                if (sph.PrepareFixedStep(encoder, caps, particles, settings, 1.0f / 60.0f, source, false, mode) !=
                    ph::GPUSPH::PrepareResult::Ready)
                {
                    return Check(false, "prepare existing SPH grid");
                }
            }
            else if (parameters == nullptr || grid.Prepare(shaders, description, count) == false)
            {
                return Check(false, "prepare common SPH grid");
            }
            std::array<double, 12> samples{};
            constexpr std::size_t Warmup = 3;
            for (std::size_t sample = 0; sample < samples.size() + Warmup; ++sample)
            {
                Ref<RHIComputeTimestamp> timestamp;
                const auto common = [&](RHIComputeCommandEncoder& commands)
                {
                    const RHIComputeBinding bindings[] = {{0, input}, {1, grid.GetRanges()}, {2, grid.GetIndices()},
                        {3, grid.GetRangeCount()}, {4, density}, {5, parameters}};
                    return grid.Record(commands, input) &&
                        commands.Dispatch(densityPipeline, bindings, {1u + (count - 1u) / 64u, 1, 1});
                };
                if (Check(isExisting ? sph.DispatchDensity(timestamp) :
                    grid.PrepareScratch() && encoder->MeasureGpuWork(common, timestamp), "record grid and Density") == false ||
                    timestamp == nullptr)
                {
                    return false;
                }
                double nanoseconds = 0.0;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                auto status = timestamp->Poll(nanoseconds);
                while (status == RHIComputeReadbackStatus::Pending && std::chrono::steady_clock::now() < deadline)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    status = timestamp->Poll(nanoseconds);
                }
                if (status != RHIComputeReadbackStatus::Ready)
                {
                    return Check(false, "Density timestamp");
                }
                if (sample >= Warmup)
                {
                    samples[sample - Warmup] = nanoseconds / 1000.0;
                }
            }
            if (encoder->Barrier(RHIComputeConsumer::BufferReadback) == false)
            {
                return false;
            }
            const auto ticket = isExisting ? sph.RequestDensityReadback() :
                encoder->RequestBufferReadback(density, 0, count * WordBytes);
            std::vector<std::uint32_t> actual(count + (isExisting ? 1u : 0u));
            const auto densities = std::span(actual).subspan(isExisting ? 1u : 0u);
            if (Check(ReadGridWords(ticket, actual) && (isExisting == false || actual.front() == 0u) &&
                CheckGridDensities(densities, particles), "SPH comparison result") == false)
            {
                return false;
            }
            std::ranges::sort(samples);
            const char* names[] = {"linked", "compact", "dense", "sparse"};
            std::cout << "opengl sph-grid points=" << count << " path=" << names[route]
                << " gpuMedianUs=" << (samples[5] + samples[6]) / 2.0 << " gpuP95Us=" << samples.back() << '\n';
        }
    }
    return true;
}
} // namespace

bool RunUniformGridCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    const auto encoder = device.CreateComputeCommandEncoder();
    GPUGridShaders shaders;
    if (Check(encoder != nullptr && LoadGridShaders(device.GetBackend(), shaders), "Grid shaders") == false)
    {
        return false;
    }
    const auto nativeCaps = device.QueryComputeCapabilities();
    auto caps = nativeCaps;
    caps.MaxGroups[0] = std::min(2u, caps.MaxGroups[0]);
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    GPUGridDescription description{{-2.0f, -2.0f, -2.0f}, 0.5f, {8, 8, 8}};
    const float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<GPUGridPosition> points{
        {-2, -2, -2, 0}, {-2.01f, -2, -2, 0}, {2, 0, 0, 0}, {-0.01f, 0, 0, 0},
        {0, 0, 0, 0}, {0.01f, 0, 0, 0}, {infinity, 0, 0, 0}, {0, nan, 0, 0}
    };
    for (std::uint32_t index = 0; index < 521; ++index)
    {
        points.push_back({static_cast<float>(index % 31) / 8.0f - 2.0f,
            static_cast<float>(index % 23) / 8.0f - 2.0f, static_cast<float>(index % 19) / 8.0f - 2.0f, 0});
    }
    for (const auto storage : {GPUGridStorage::Dense, GPUGridStorage::Sparse})
    {
        description.m_Storage = storage;
        if (VerifyGrid(resources, caps, pFrame, shaders, description, {}) == false ||
            VerifyGrid(resources, caps, pFrame, shaders, description, points) == false ||
            VerifyGrid(resources, caps, pFrame, shaders, description, std::span(points).subspan(6, 2)) == false)
        {
            return false;
        }
    }
    auto smallCaps = caps;
    smallCaps.MaxStorageBufferBytes = 64;
    GPUUniformGrid small(CreateRef<GPUComputeResources>(encoder, smallCaps), smallCaps);
    const bool rejectsCapacity = small.Prepare(shaders, description, 8) == false;
    description.m_Dimensions = {1u << 24, 256, 2};
    GPUUniformGrid invalid(resources, caps);
    std::cout << pBackend << " grid correctnessCases=6\n";
    return Check(rejectsCapacity && invalid.Prepare(shaders, description, 1) == false,
        "reject Buffer capacity and Cell ID overflow") &&
        (device.GetBackend() != RHIBackend::OpenGL || CompareSPHGrid(encoder, nativeCaps, shaders));
}

bool RunIndirectCases(Raven::RHIDevice& device, const char* pBackend, Raven::RHISceneFrameLifecycle* pFrame)
{
    using namespace Raven;
    const auto caps = device.QueryComputeCapabilities();
    const auto encoder = device.CreateComputeCommandEncoder();
    RHIComputePipelineSpecification argumentsShader;
    RHIComputePipelineSpecification scanShader;
    RHIComputePipelineSpecification compactionShader;
    RHIComputePipelineSpecification consumerShader;
    if (device.GetBackend() == RHIBackend::OpenGL)
    {
        std::ifstream file("../Tests/ComputeShaders/IndirectCheck.comp", std::ios::binary);
        consumerShader.OpenGLSource.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    else if (LoadComputeTestShader(device.GetBackend(), "IndirectCheck", "IndirectCheck", consumerShader) == false)
    {
        return Check(false, "load Indirect consumer shader");
    }
    if (Check(encoder != nullptr && caps.SupportsIndirectDispatch &&
        LoadComputeTestShader(device.GetBackend(), "IndirectArguments", "IndirectArguments", argumentsShader) &&
        LoadComputeTestShader(device.GetBackend(), "Scan", "Scan-64", scanShader) &&
        LoadComputeTestShader(device.GetBackend(), "StreamCompaction", "StreamCompaction", compactionShader),
        "prepare Indirect shaders") == false)
    {
        return false;
    }
    auto resources = CreateRef<GPUComputeResources>(encoder, caps);
    consumerShader.LocalSize = {64, 1, 1};
    consumerShader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite}
    };
    const auto consumer = resources->AcquirePipeline(consumerShader);
    constexpr std::uint32_t Capacity = 65;
    if (Check(consumer != nullptr, "create Indirect consumer pipeline") == false)
    {
        return false;
    }
    // 同じ計画と引数 Buffer を複数 Frame で再利用し、取り出し元の件数だけを変える。
    for (const bool isFallback : {false, true})
    {
        auto limits = caps;
        limits.SupportsIndirectDispatch = isFallback == false;
        limits.SupportsIndirectDraw = isFallback == false;
        if (isFallback)
        {
            limits.MaxGroups[0] = 1;
        }
        auto arguments = CreateRef<GPUIndirectArguments>(resources, limits);
        auto compact = CreateRef<GPUStreamCompaction>(resources, caps);
        if (Check(arguments->Prepare(argumentsShader, Capacity, 64, 3) &&
            compact->Prepare(compactionShader, scanShader, Capacity, Capacity, 64), "prepare Indirect plans") == false)
        {
            return false;
        }
        for (const auto count : {0u, 1u, Capacity, 0xffffffffu})
        {
            const auto effective = std::min(count, isFallback ? 64u : Capacity);
            std::array<std::uint32_t, Capacity> flags{};
            std::fill_n(flags.begin(), effective, 1u);
            const auto input = encoder->CreateStorageBuffer(sizeof(flags), flags.data());
            const auto invalid = count == 0xffffffffu ? encoder->CreateStorageBuffer(sizeof(count), &count) : nullptr;
            std::array<std::uint32_t, Capacity + 1> zeros{};
            const auto output = encoder->CreateStorageBuffer(sizeof(zeros), zeros.data());
            auto ticket = CreateRef<Ref<RHIComputeReadback>>();
            const auto record = [arguments, compact, consumer, input, invalid, output, ticket](RHIComputeCommandEncoder& commands)
            {
                const RHIComputeBinding bindings[] = {{0, arguments->GetEffectiveCount()}, {1, compact->GetIndices()}, {2, output}};
                if (compact->Record(commands, input) == false ||
                    arguments->Record(commands, invalid != nullptr ? invalid : compact->GetWrittenCount()) == false ||
                    arguments->Dispatch(commands, consumer, bindings) == false ||
                    commands.Barrier(RHIComputeConsumer::BufferReadback) == false)
                {
                    return false;
                }
                *ticket = commands.RequestBufferReadback(output, 0, (Capacity + 1) * WordBytes);
                return *ticket != nullptr;
            };
            const auto readbacks = encoder->GetStatistics().Readbacks;
            std::array<std::uint32_t, Capacity + 1> expected{};
            expected[0] = isFallback ? 64u : (effective == 0 ? 0u : (1u + (effective - 1u) / 64u) * 64u);
            std::iota(expected.begin() + 1, expected.begin() + 1 + effective, 1u);
            if (Check(input != nullptr && output != nullptr && (count != 0xffffffffu || invalid != nullptr) &&
                compact->PrepareScratch() && Submit(*encoder, pFrame, record) && Read(*ticket, expected) &&
                encoder->GetStatistics().Readbacks == readbacks + 1, "Indirect dispatch groups and guarded output") == false)
            {
                return false;
            }
        }
    }
    std::cout << pBackend << " indirect dispatch cases=8\n";
    return true;
}
