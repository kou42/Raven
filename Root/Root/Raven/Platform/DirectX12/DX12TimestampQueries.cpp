#include "DX12TimestampQueries.h"

#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

namespace Raven
{

DX12TimestampQueries::~DX12TimestampQueries()
{
    Shutdown();
}

void DX12TimestampQueries::Init(
    ID3D12Device* device, std::uint32_t slotCount, std::uint64_t frequency)
{
    Shutdown();
    if (device == nullptr || frequency == 0u)
    {
        return;
    }

    D3D12_QUERY_HEAP_DESC heapDescription{};
    heapDescription.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    heapDescription.Count = s_MaximumIntervals * 2u;
    D3D12_HEAP_PROPERTIES readbackHeap{};
    readbackHeap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC readbackDescription{};
    readbackDescription.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    readbackDescription.Width = sizeof(std::uint64_t) * s_MaximumIntervals * 2u;
    readbackDescription.Height = 1;
    readbackDescription.DepthOrArraySize = 1;
    readbackDescription.MipLevels = 1;
    readbackDescription.SampleDesc.Count = 1;
    readbackDescription.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    std::vector<Slot> slots(slotCount);
    for (Slot& slot : slots)
    {
        if (FAILED(device->CreateQueryHeap(&heapDescription, IID_PPV_ARGS(slot.Heap.GetAddressOf()))) ||
            FAILED(device->CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE,
                &readbackDescription, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                IID_PPV_ARGS(slot.Readback.GetAddressOf()))))
        {
            // 計測できないだけなので、Contextの初期化は続けます。
            return;
        }
    }
    m_Slots = std::move(slots);
    m_Frequency = frequency;
}

void DX12TimestampQueries::Resolve(std::uint32_t slot)
{
    if (slot >= m_Slots.size() || m_Slots[slot].Results.empty() == true)
    {
        return;
    }
    Slot& current = m_Slots[slot];
    const D3D12_RANGE readRange{ 0, sizeof(std::uint64_t) * 2u * current.Results.size() };
    void* mapped = nullptr;
    const bool available = SUCCEEDED(current.Readback->Map(0, &readRange, &mapped)) && mapped != nullptr;
    const std::uint64_t* ticks = static_cast<const std::uint64_t*>(mapped);
    for (std::size_t interval = 0u; interval < current.Results.size(); ++interval)
    {
        const double nanoseconds = available == true ?
            static_cast<double>(ticks[interval * 2u + 1u] - ticks[interval * 2u]) * 1.0e9 /
                static_cast<double>(m_Frequency) : 0.0;
        current.Results[interval]->Complete(available, nanoseconds);
    }
    if (available == true)
    {
        const D3D12_RANGE writtenRange{ 0, 0 };
        current.Readback->Unmap(0, &writtenRange);
    }
    current.Results.clear();
}

Ref<RHICompletedComputeTimestamp> DX12TimestampQueries::Begin(
    ID3D12GraphicsCommandList* commands, std::uint32_t slot, std::uint32_t& outInterval)
{
    if (slot >= m_Slots.size() || m_Slots[slot].Results.size() >= s_MaximumIntervals)
    {
        return nullptr;
    }
    Slot& current = m_Slots[slot];
    outInterval = static_cast<std::uint32_t>(current.Results.size());
    current.Results.push_back(CreateRef<RHICompletedComputeTimestamp>());
    commands->EndQuery(current.Heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, outInterval * 2u);
    return current.Results.back();
}

void DX12TimestampQueries::End(
    ID3D12GraphicsCommandList* commands, std::uint32_t slot, std::uint32_t interval)
{
    Slot& current = m_Slots[slot];
    commands->EndQuery(current.Heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, interval * 2u + 1u);
    commands->ResolveQueryData(current.Heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, interval * 2u, 2u,
        current.Readback.Get(), sizeof(std::uint64_t) * interval * 2u);
}

void DX12TimestampQueries::Shutdown()
{
    for (Slot& slot : m_Slots)
    {
        for (const auto& result : slot.Results)
        {
            result->Complete(false, 0.0);
        }
    }
    m_Slots.clear();
    m_Frequency = 0u;
}

} // namespace Raven
