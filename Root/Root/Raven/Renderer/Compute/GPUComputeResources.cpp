#include "Raven/Renderer/Compute/GPUComputeResources.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace Raven
{
GPUComputeResources::GPUComputeResources(Ref<RHIComputeCommandEncoder> encoder,
    const RHIComputeCapabilities& capabilities)
    : m_Encoder(std::move(encoder)),
      m_MaxBytes(static_cast<std::size_t>(std::min<std::uint64_t>(
          capabilities.MaxStorageBufferBytes, std::numeric_limits<std::size_t>::max())) & ~std::size_t{3})
{
}

Ref<RHIComputePipeline> GPUComputeResources::AcquirePipeline(const RHIComputePipelineSpecification& specification)
{
    if (m_Encoder == nullptr || m_Encoder->CanPrepareResources() == false)
    {
        return nullptr;
    }

    // Encoder が Backend、Device、所有権の境界。失敗した Pipeline は保持しない。
    const auto entry = std::ranges::find(m_Pipelines, specification, &PipelineEntry::m_Specification);
    if (entry != m_Pipelines.end())
    {
        return entry->m_Pipeline;
    }
    auto pipeline = m_Encoder->CreatePipeline(specification);
    if (pipeline != nullptr)
    {
        m_Pipelines.push_back({specification, pipeline});
    }
    return pipeline;
}

const Ref<RHIComputeCommandEncoder>& GPUComputeResources::GetEncoder() const
{
    return m_Encoder;
}

std::size_t GPUComputeResources::QueryScratchBytes(std::size_t count, std::size_t stride,
    std::size_t alignment) const
{
    if (count == 0 || stride == 0 || std::has_single_bit(alignment) == false || count > m_MaxBytes / stride)
    {
        return 0;
    }
    // DX12 の Raw UAV を含め、すべての Backend で 4 byte 単位にする。
    alignment = std::max(alignment, std::size_t{4});
    const auto bytes = count * stride;
    const auto remainder = bytes & (alignment - 1);
    const auto padding = remainder == 0 ? 0 : alignment - remainder;
    return padding <= m_MaxBytes - bytes ? bytes + padding : 0;
}

Ref<RHIComputeResource> GPUComputeResources::AcquireScratch(std::size_t bytes)
{
    bytes = QueryScratchBytes(bytes, 1);
    if (bytes == 0 || m_Encoder == nullptr || m_Encoder->CanPrepareResources() == false)
    {
        return nullptr;
    }

    for (auto& entry : m_Scratch)
    {
        if (entry.m_Completion != nullptr)
        {
            const auto status = entry.m_Completion->Poll();
            if (status == RHIComputeReadbackStatus::Failed)
            {
                entry.m_Buffer.reset();
            }
            if (status == RHIComputeReadbackStatus::Ready)
            {
                entry.m_Completion.reset();
            }
        }
    }
    // Retire せず最後の参照を手放した貸し出しは、完了を証明できないため廃棄する。
    std::erase_if(m_Scratch, [](const ScratchEntry& entry)
    {
        return entry.m_Buffer == nullptr || (entry.m_IsLeased && entry.m_Buffer.use_count() == 1);
    });

    ScratchEntry* pBest = nullptr;
    ScratchEntry* pGrow = nullptr;
    for (auto& entry : m_Scratch)
    {
        if (entry.m_IsLeased || entry.m_Completion != nullptr || entry.m_Buffer.use_count() != 1)
        {
            continue;
        }
        if (entry.m_Bytes >= bytes)
        {
            if (pBest == nullptr || entry.m_Bytes < pBest->m_Bytes)
            {
                pBest = &entry;
            }
        }
        else if (pGrow == nullptr || entry.m_Bytes > pGrow->m_Bytes)
        {
            pGrow = &entry;
        }
    }
    if (pBest != nullptr)
    {
        pBest->m_IsLeased = true;
        return pBest->m_Buffer;
    }

    if (pGrow != nullptr && pGrow->m_Bytes <= m_MaxBytes / 2)
    {
        bytes = std::max(bytes, pGrow->m_Bytes * 2);
    }
    auto buffer = m_Encoder->CreateStorageBuffer(bytes, nullptr);
    if (buffer == nullptr)
    {
        return nullptr;
    }
    if (pGrow != nullptr)
    {
        *pGrow = {buffer, bytes, nullptr, true};
    }
    else
    {
        m_Scratch.push_back({buffer, bytes, nullptr, true});
    }
    return buffer;
}

bool GPUComputeResources::RetireScratch(Ref<RHIComputeResource>& buffer)
{
    const auto entry = std::ranges::find(m_Scratch, buffer, &ScratchEntry::m_Buffer);
    if (entry == m_Scratch.end() || entry->m_IsLeased == false)
    {
        return false;
    }
    auto completion = m_Encoder->TrackCompletion();
    if (completion == nullptr)
    {
        DiscardScratch(buffer);
        return false;
    }
    entry->m_Completion = std::move(completion);
    entry->m_IsLeased = false;
    buffer.reset();
    return true;
}

void GPUComputeResources::DiscardScratch(Ref<RHIComputeResource>& buffer)
{
    const auto entry = std::ranges::find(m_Scratch, buffer, &ScratchEntry::m_Buffer);
    if (entry != m_Scratch.end() && entry->m_IsLeased)
    {
        m_Scratch.erase(entry);
        buffer.reset();
    }
}
} // namespace Raven
