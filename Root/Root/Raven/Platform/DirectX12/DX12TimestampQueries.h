#pragma once

#include "Raven/Core/Base.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <vector>

namespace Raven
{
class RHICompletedComputeTimestamp;

// Graphics命令の区間GPU時間を、Frame別のQuery HeapとReadback Bufferで計測します。
// 結果はそのFrameのFence完了後に回収し、GPUの完了を待ちません。
class DX12TimestampQueries final
{
public:
    // 1 Frameで計測できる区間数です。超えた区間は計測せず、描画だけを続けます。
    static constexpr std::uint32_t s_MaximumIntervals = 16u;

    DX12TimestampQueries() = default;
    ~DX12TimestampQueries();

    DX12TimestampQueries(const DX12TimestampQueries&) = delete;
    DX12TimestampQueries& operator=(const DX12TimestampQueries&) = delete;

    // frequencyが0の環境では計測せず、Beginがnullptrを返します。
    void Init(ID3D12Device* device, std::uint32_t slotCount, std::uint64_t frequency);
    // SlotのFence完了後に呼び、前回Submitした区間の結果を公開します。
    void Resolve(std::uint32_t slot);
    // 区間の番号をoutIntervalへ返します。Endには同じ番号を渡します。
    Ref<RHICompletedComputeTimestamp> Begin(
        ID3D12GraphicsCommandList* commands, std::uint32_t slot, std::uint32_t& outInterval);
    void End(ID3D12GraphicsCommandList* commands, std::uint32_t slot, std::uint32_t interval);
    // GPU使用完了後に呼びます。未回収の結果は失敗として公開します。
    void Shutdown();

private:
    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D12QueryHeap> Heap;
        Microsoft::WRL::ComPtr<ID3D12Resource> Readback;
        std::vector<Ref<RHICompletedComputeTimestamp>> Results;
    };

    std::uint64_t m_Frequency = 0u;
    std::vector<Slot> m_Slots;
};

} // namespace Raven
