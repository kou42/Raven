#include "Raven/Renderer/Compute/GPUExclusiveScan.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>
#include <numeric>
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
