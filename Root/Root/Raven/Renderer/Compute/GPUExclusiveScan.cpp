#include "Raven/Renderer/Compute/GPUExclusiveScan.h"

#include <algorithm>
#include <limits>

namespace Raven
{
namespace
{
constexpr std::size_t WordBytes = sizeof(std::uint32_t);
}

GPUExclusiveScan::GPUExclusiveScan(Ref<GPUComputeResources> resources, const RHIComputeCapabilities& capabilities)
    : m_Resources(std::move(resources)), m_Capabilities(capabilities)
{
}

GPUExclusiveScan::~GPUExclusiveScan()
{
    DiscardScratch();
}

bool GPUExclusiveScan::Prepare(RHIComputePipelineSpecification shader, std::uint32_t count, std::uint32_t workgroupSize)
{
    if (m_Resources == nullptr || m_Pipeline != nullptr || m_Capabilities.Supported == false ||
        (workgroupSize != 64 && workgroupSize != 128 && workgroupSize != 256) ||
        workgroupSize > m_Capabilities.MaxLocalSize[0] || workgroupSize > m_Capabilities.MaxInvocations ||
        m_Capabilities.MaxStorageBufferSlots < 4 || m_Capabilities.MaxGroups[0] == 0)
    {
        return false;
    }
    const auto prefixBytes = m_Resources->QueryScratchBytes(std::max(1u, count), WordBytes);
    if (prefixBytes == 0)
    {
        return false;
    }
    shader.LocalSize = {workgroupSize, 1, 1};
    shader.Layout = {
        {0, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read},
        {1, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::ReadWrite},
        {2, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Write},
        {3, RHIComputeBindingType::StorageBuffer, RHIComputeAccess::Read}
    };
    auto pipeline = m_Resources->AcquirePipeline(shader);
    if (pipeline == nullptr)
    {
        return false;
    }
    const auto& encoder = m_Resources->GetEncoder();
    auto prefix = encoder->CreateStorageBuffer(prefixBytes, nullptr);
    auto total = encoder->CreateStorageBuffer(WordBytes, nullptr);
    Ref<RHIComputeResource> emptyInput;
    if (count == 0)
    {
        // RHI は全 Binding に有効な Buffer を要求する。空入力の Shader はこの値を参照しない。
        emptyInput = encoder->CreateStorageBuffer(WordBytes, nullptr);
    }
    if (prefix == nullptr || total == nullptr || (count == 0 && emptyInput == nullptr))
    {
        return false;
    }
    std::vector<Level> levels;
    std::size_t scratchBytes = 0;
    for (;;)
    {
        const auto blocks = 1u + (std::max(1u, count) - 1u) / workgroupSize;
        Level level;
        level.m_Groups = std::min(blocks, m_Capabilities.MaxGroups[0]);
        std::uint32_t parameters[] = {count, blocks, level.m_Groups, 0};
        level.m_ScanParameters = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
        if (blocks != 1)
        {
            parameters[3] = 1;
            level.m_OffsetParameters = encoder->CreateStorageBuffer(sizeof(parameters), parameters);
            level.m_Bytes = m_Resources->QueryScratchBytes(blocks, WordBytes);
            if (level.m_OffsetParameters == nullptr || level.m_Bytes == 0 ||
                level.m_Bytes > (std::numeric_limits<std::size_t>::max() - scratchBytes) / 2)
            {
                return false;
            }
            // 次段への Block Sum と、降順に伝播する次段の Prefix をそれぞれ確保する。
            scratchBytes += 2 * level.m_Bytes;
        }
        if (level.m_ScanParameters == nullptr)
        {
            return false;
        }
        levels.push_back(std::move(level));
        if (blocks == 1)
        {
            break;
        }
        count = blocks;
    }
    m_Pipeline = std::move(pipeline);
    m_Prefix = std::move(prefix);
    m_Total = std::move(total);
    m_EmptyInput = std::move(emptyInput);
    m_Levels = std::move(levels);
    m_ScratchBytes = scratchBytes;
    return true;
}

std::size_t GPUExclusiveScan::GetScratchBytes() const
{
    return m_ScratchBytes;
}

bool GPUExclusiveScan::PrepareScratch()
{
    if (m_Pipeline == nullptr || m_IsScratchPrepared)
    {
        return false;
    }
    for (auto& level : m_Levels)
    {
        if (level.m_Bytes != 0)
        {
            level.m_Sums = m_Resources->AcquireScratch(level.m_Bytes);
            level.m_Prefix = m_Resources->AcquireScratch(level.m_Bytes);
            if (level.m_Sums == nullptr || level.m_Prefix == nullptr)
            {
                DiscardScratch();
                return false;
            }
        }
    }
    m_IsScratchPrepared = true;
    return true;
}

bool GPUExclusiveScan::Record(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input)
{
    return RecordInternal(encoder, input, true);
}

bool GPUExclusiveScan::RecordInternal(RHIComputeCommandEncoder& encoder, const Ref<RHIComputeResource>& input,
    bool shouldRetireScratch)
{
    if (m_IsScratchPrepared == false || m_Resources->GetEncoder().get() != &encoder ||
        (input == nullptr) != (m_EmptyInput != nullptr) || input == m_Prefix || input == m_Total)
    {
        return false;
    }
    const auto prefixAt = [&](std::size_t index) -> const Ref<RHIComputeResource>&
    {
        return index == 0 ? m_Prefix : m_Levels[index - 1].m_Prefix;
    };
    const auto dispatch = [&](std::uint32_t groups, const Ref<RHIComputeResource>& source,
        const Ref<RHIComputeResource>& prefix, const Ref<RHIComputeResource>& sums,
        const Ref<RHIComputeResource>& parameters)
    {
        const RHIComputeBinding bindings[] = {{0, source}, {1, prefix}, {2, sums}, {3, parameters}};
        return encoder.Dispatch(m_Pipeline, bindings, {groups, 1, 1}) &&
            encoder.Barrier(RHIComputeConsumer::Storage);
    };
    bool isRecorded = true;
    for (std::size_t index = 0; index < m_Levels.size() && isRecorded; ++index)
    {
        const auto& level = m_Levels[index];
        const auto& source = index == 0 ? (input == nullptr ? m_EmptyInput : input) : m_Levels[index - 1].m_Sums;
        const auto& sums = level.m_Sums != nullptr ? level.m_Sums : m_Total;
        isRecorded = dispatch(level.m_Groups, source, prefixAt(index), sums, level.m_ScanParameters);
    }
    // 上位の確定済み Prefix を、直下の各 Block 内の Prefix へ加える。
    for (std::size_t index = m_Levels.size() - 1; index > 0 && isRecorded; --index)
    {
        const auto& level = m_Levels[index - 1];
        isRecorded = dispatch(level.m_Groups, prefixAt(index), prefixAt(index - 1), m_Total, level.m_OffsetParameters);
    }
    if (isRecorded && shouldRetireScratch == false)
    {
        return true;
    }
    // 部分記録の失敗でも、それまでの Dispatch に必要な Scratch は GPU 完了まで再利用しない。
    for (auto& level : m_Levels)
    {
        if (level.m_Bytes != 0)
        {
            const bool areSumsRetired = m_Resources->RetireScratch(level.m_Sums);
            const bool isPrefixRetired = m_Resources->RetireScratch(level.m_Prefix);
            isRecorded = isRecorded && areSumsRetired && isPrefixRetired;
        }
    }
    m_IsScratchPrepared = false;
    return isRecorded;
}

const Ref<RHIComputeResource>& GPUExclusiveScan::GetPrefix() const
{
    return m_Prefix;
}

const Ref<RHIComputeResource>& GPUExclusiveScan::GetTotal() const
{
    return m_Total;
}

void GPUExclusiveScan::DiscardScratch()
{
    for (auto& level : m_Levels)
    {
        m_Resources->DiscardScratch(level.m_Sums);
        m_Resources->DiscardScratch(level.m_Prefix);
    }
    m_IsScratchPrepared = false;
}
} // namespace Raven
