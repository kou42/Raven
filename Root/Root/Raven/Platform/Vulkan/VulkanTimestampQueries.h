#pragma once

#include "Raven/Core/Base.h"

#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <vector>

namespace Raven
{
class RHICompletedComputeTimestamp;
class VulkanDevice;

// Graphics命令の区間GPU時間を、Frame Slot別のQuery Poolで計測します。
// 結果はそのSlotのFence完了後に回収し、GPUの完了を待ちません。
class VulkanTimestampQueries final
{
public:
    // 1 Frameで計測できる区間数です。超えた区間は計測せず、描画だけを続けます。
    static constexpr uint32_t s_MaximumIntervals = 16u;

    VulkanTimestampQueries() = default;
    ~VulkanTimestampQueries();

    VulkanTimestampQueries(const VulkanTimestampQueries&) = delete;
    VulkanTimestampQueries& operator=(const VulkanTimestampQueries&) = delete;

    // SlotのFence完了後、Render Passの外で呼びます。前回の結果を公開し、Queryを初期化します。
    // 計測できない環境ではPoolを作らず、Beginがnullptrを返します。
    void BeginFrame(const VulkanDevice& device, VkCommandBuffer commands,
        uint32_t slot, uint32_t slotCount, bool wasSubmitted);
    // 区間の番号をoutIntervalへ返します。Endには同じ番号を渡します。
    Ref<RHICompletedComputeTimestamp> Begin(VkCommandBuffer commands, uint32_t slot, uint32_t& outInterval);
    void End(VkCommandBuffer commands, uint32_t slot, uint32_t interval);
    // GPU使用完了後、Device破棄より先に呼びます。未回収の結果は失敗として公開します。
    void Shutdown();

private:
    struct Slot
    {
        VkQueryPool Pool = VK_NULL_HANDLE;
        std::vector<Ref<RHICompletedComputeTimestamp>> Results;
    };

    bool Init(const VulkanDevice& device, uint32_t slotCount);

    VkDevice m_Device = VK_NULL_HANDLE;
    bool m_IsSupported = false;
    double m_Period = 0.0;
    std::uint64_t m_Mask = 0u;
    std::vector<Slot> m_Slots;
};

} // namespace Raven
