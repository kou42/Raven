#include "Raven/Renderer/Compute/GPURadixSort.h"

#include <algorithm>
#include <limits>

namespace Raven
{
namespace
{
constexpr std::uint32_t WorkgroupSize = 64;
static_assert(sizeof(GPURadixPair) == 2 * sizeof(std::uint32_t));
}

GPURadixSort::GPURadixSort(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

GPURadixSort::~GPURadixSort()
{
    DiscardScratch();
}

bool GPURadixSort::Prepare(RHIComputePipelineSpecification shader, RHIComputePipelineSpecification scanShader,
    std::uint32_t count, std::uint32_t radixBits)
{
    if (m_Result != nullptr || m_Resources == nullptr || m_Capabilities.Supported == false ||
        (radixBits != 2 && radixBits != 4) || m_Capabilities.MaxGroups[0] == 0 ||
        m_Capabilities.MaxLocalSize[0] < WorkgroupSize || m_Capabilities.MaxInvocations < WorkgroupSize ||
        m_Capabilities.MaxStorageBufferSlots < 5)
    {
        return false;
    }
    const auto pairBytes = m_Resources->QueryScratchBytes(std::max(count, 1u), sizeof(GPURadixPair));
    if (pairBytes == 0)
    {
        return false;
    }
    const auto& encoder = m_Resources->GetEncoder();
    if (encoder == nullptr)
    {
        return false;
    }
    auto result = encoder->CreateStorageBuffer(pairBytes, nullptr);
    if (result == nullptr)
    {
        return false;
    }
    if (count == 0)
    {
        m_Result = std::move(result);
        return true;
    }
    const auto blocks = 1u + (count - 1u) / WorkgroupSize;
    const auto bins = 1u << radixBits;
    const auto histogramBytes = m_Resources->QueryScratchBytes(blocks, bins * sizeof(std::uint32_t));
    if (histogramBytes == 0 || blocks > std::numeric_limits<std::uint32_t>::max() / bins)
    {
        return false;
    }
    const auto groups = std::min(blocks, m_Capabilities.MaxGroups[0]);
    shader.LocalSize = {WorkgroupSize, 1, 1};
    shader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {3, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {4, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}
    };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    auto scan = std::make_unique<GPUExclusiveScan>(m_Resources, m_Capabilities);
    if (pipeline == nullptr || scan->Prepare(std::move(scanShader), blocks * bins, WorkgroupSize) == false)
    {
        return false;
    }
    const auto availableBytes = std::numeric_limits<std::size_t>::max() - pairBytes;
    if (scan->GetScratchBytes() > availableBytes ||
        histogramBytes > (availableBytes - scan->GetScratchBytes()) / 2)
    {
        return false;
    }
    std::vector<Digit> digits;
    for (std::uint32_t shift = 0; shift < 32; shift += radixBits)
    {
        std::uint32_t parameters[] = {count, blocks, bins, shift, groups, 0};
        auto histogram = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
        parameters[5] = 1;
        auto scatter = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
        if (histogram == nullptr || scatter == nullptr)
        {
            return false;
        }
        digits.push_back({std::move(histogram), std::move(scatter)});
    }
    m_Result = std::move(result);
    m_Pipeline = std::move(pipeline);
    m_Scan = std::move(scan);
    m_Digits = std::move(digits);
    m_PairBytes = pairBytes;
    m_HistogramBytes = histogramBytes;
    m_Groups = groups;
    return true;
}

bool GPURadixSort::PrepareScratch()
{
    if (m_Result == nullptr || m_IsScratchPrepared)
    {
        return false;
    }
    if (m_Scan != nullptr)
    {
        m_Ping = m_Resources->AcquireScratch(m_PairBytes);
        m_Histogram = m_Resources->AcquireScratch(m_HistogramBytes);
        if (m_Ping == nullptr || m_Histogram == nullptr || m_Scan->PrepareScratch() == false)
        {
            DiscardScratch();
            return false;
        }
    }
    m_IsScratchPrepared = true;
    return true;
}

bool GPURadixSort::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input)
{
    if (m_IsScratchPrepared == false || m_Resources->GetEncoder().get() != &encoder ||
        (input == nullptr) != m_Digits.empty() || input == m_Result)
    {
        return false;
    }
    m_IsScratchPrepared = false;
    if (m_Digits.empty())
    {
        return true;
    }
    const auto dispatch = [&](const Ref<RHIComputeResource>& source, const Ref<RHIComputeResource>& target,
        const Ref<RHIComputeResource>& parameters)
    {
        const RHIComputeBinding bindings[] = {{0, source}, {1, target}, {2, m_Histogram},
            {3, m_Scan->GetPrefix()}, {4, parameters}};
        return encoder.Dispatch(m_Pipeline, bindings, {m_Groups, 1, 1}) && encoder.Barrier(RHIComputeConsumer::Storage);
    };
    bool isRecorded = true;
    for (std::size_t index = 0; index < m_Digits.size() && isRecorded; ++index)
    {
        const bool writesPing = index % 2 == 0;
        const auto& source = index == 0 ? input : (writesPing ? m_Result : m_Ping);
        const auto& target = writesPing ? m_Ping : m_Result;
        const auto& digit = m_Digits[index];
        // 全 Digit を同一 Encoder に順に記録し、Storage Barrier で区切って Scan の Scratch を共有する。
        isRecorded = dispatch(source, target, digit.m_HistogramParameters) &&
            m_Scan->RecordInternal(encoder, m_Histogram, index + 1 == m_Digits.size()) &&
            dispatch(source, target, digit.m_ScatterParameters);
    }
    if (isRecorded == false)
    {
        // 中途で止まった計画の Scan Scratch は完了状態を推測せず、プールから除外する。
        m_Scan->DiscardScratch();
    }
    const bool isPingRetired = m_Resources->RetireScratch(m_Ping);
    const bool isHistogramRetired = m_Resources->RetireScratch(m_Histogram);
    return isRecorded && isPingRetired && isHistogramRetired;
}

const Ref<RHIComputeResource>& GPURadixSort::GetResult() const
{
    return m_Result;
}

std::size_t GPURadixSort::GetScratchBytes() const
{
    // Scan の Prefix も Sort の一時領域として数える。結果、定数、Scan の Total 4 byte は別。
    return m_Scan != nullptr ? m_PairBytes + 2 * m_HistogramBytes + m_Scan->GetScratchBytes() : 0;
}

void GPURadixSort::DiscardScratch()
{
    if (m_Resources != nullptr)
    {
        m_Resources->DiscardScratch(m_Ping);
        m_Resources->DiscardScratch(m_Histogram);
    }
}
} // namespace Raven
