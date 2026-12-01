#include "Raven/Renderer/Compute/GPUStreamCompaction.h"

#include <algorithm>
#include <limits>

namespace Raven
{
namespace
{
constexpr std::uint32_t WorkgroupSize = 64;
constexpr std::size_t WordBytes = sizeof(std::uint32_t);
}

GPUStreamCompaction::GPUStreamCompaction(Ref<GPUComputeResources> resources,
    const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

bool GPUStreamCompaction::Prepare(RHIComputePipelineSpecification shader, RHIComputePipelineSpecification scanShader,
    std::uint32_t count, std::uint32_t capacity, std::uint32_t scanWorkgroupSize)
{
    if (m_Scan != nullptr || m_Resources == nullptr || m_Capabilities.Supported == false ||
        m_Capabilities.MaxLocalSize[0] < WorkgroupSize || m_Capabilities.MaxInvocations < WorkgroupSize ||
        m_Capabilities.MaxStorageBufferSlots < 6 || m_Capabilities.MaxGroups[0] == 0)
    {
        return false;
    }
    // 空入力・容量0でも RHI Binding に必要な最小領域を確保する。
    const auto flagsBytes = m_Resources->QueryScratchBytes(std::max(1u, count), WordBytes);
    const auto indexBytes = m_Resources->QueryScratchBytes(std::max(1u, capacity), WordBytes);
    if (flagsBytes == 0 || indexBytes == 0)
    {
        return false;
    }
    shader.LocalSize = {WorkgroupSize, 1, 1};
    shader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {3, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {4, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {5, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}
    };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    if (pipeline == nullptr)
    {
        return false;
    }
    auto scan = std::make_unique<GPUExclusiveScan>(m_Resources, m_Capabilities);
    if (scan->Prepare(std::move(scanShader), count, scanWorkgroupSize) == false)
    {
        return false;
    }

    const auto groups = std::min({1u + (std::max(1u, count) - 1u) / WorkgroupSize,
        m_Capabilities.MaxGroups[0], std::numeric_limits<std::uint32_t>::max() / WorkgroupSize});
    const auto& encoder = m_Resources->GetEncoder();
    auto normalized = encoder->CreateStorageBuffer(flagsBytes, nullptr);
    auto indices = encoder->CreateStorageBuffer(indexBytes, nullptr);
    auto writtenCount = encoder->CreateStorageBuffer(WordBytes, nullptr);
    Ref<RHIComputeResource> normalizeParameters;
    if (count != 0)
    {
        const std::uint32_t parameters[] = {count, capacity, groups * WorkgroupSize, 0};
        normalizeParameters = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
    }
    const std::uint32_t parameters[] = {count, capacity, groups * WorkgroupSize, 1};
    auto scatterParameters = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
    if (normalized == nullptr || indices == nullptr || writtenCount == nullptr || scatterParameters == nullptr ||
        (count != 0 && normalizeParameters == nullptr))
    {
        return false;
    }

    m_Scan = std::move(scan);
    m_Pipeline = std::move(pipeline);
    m_Normalized = std::move(normalized);
    m_Indices = std::move(indices);
    m_WrittenCount = std::move(writtenCount);
    m_NormalizeParameters = std::move(normalizeParameters);
    m_ScatterParameters = std::move(scatterParameters);
    m_Count = count;
    m_Groups = groups;
    return true;
}

bool GPUStreamCompaction::PrepareScratch()
{
    m_IsScratchPrepared = m_Scan != nullptr && (m_IsScratchPrepared || m_Scan->PrepareScratch());
    return m_IsScratchPrepared;
}

bool GPUStreamCompaction::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& flags)
{
    if (m_IsScratchPrepared == false || m_Resources->GetEncoder().get() != &encoder ||
        (flags == nullptr) != (m_Count == 0) || flags == m_Indices || flags == m_WrittenCount ||
        flags == m_Scan->GetTotal())
    {
        return false;
    }
    const auto dispatch = [&](const Ref<RHIComputeResource>& input, const Ref<RHIComputeResource>& output,
        const Ref<RHIComputeResource>& parameters)
    {
        const RHIComputeBinding bindings[] = {{0, input}, {1, output}, {2, m_Scan->GetPrefix()},
            {3, m_Scan->GetTotal()}, {4, m_WrittenCount}, {5, parameters}};
        return encoder.Dispatch(m_Pipeline, bindings, {m_Groups, 1, 1}) && encoder.Barrier(RHIComputeConsumer::Storage);
    };
    if (m_Count != 0 && dispatch(flags, m_Normalized, m_NormalizeParameters) == false)
    {
        return false;
    }
    m_IsScratchPrepared = false;
    return m_Scan->Record(encoder, m_Count == 0 ? nullptr : m_Normalized) &&
        dispatch(m_Normalized, m_Indices, m_ScatterParameters);
}

const Ref<RHIComputeResource>& GPUStreamCompaction::GetIndices() const
{
    return m_Indices;
}

Ref<RHIComputeResource> GPUStreamCompaction::GetTotalCount() const
{
    return m_Scan != nullptr ? m_Scan->GetTotal() : nullptr;
}

const Ref<RHIComputeResource>& GPUStreamCompaction::GetWrittenCount() const
{
    return m_WrittenCount;
}
} // namespace Raven
