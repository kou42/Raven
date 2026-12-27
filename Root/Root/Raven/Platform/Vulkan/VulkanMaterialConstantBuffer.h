#pragma once

#include "Raven/Renderer/RHI/RHIMaterialProperties.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace Raven
{
class VulkanDevice;

// Push Constantの80byteに収まらないRHISceneMaterialConstantsを、Frame Slot別の
// Host Visible + Coherent Uniform BufferへDrawごとに書き込みます。
// 各Slotの操作は、そのSlotのFence完了後からSubmitまでの間に限ります。
class VulkanMaterialConstantBuffer final
{
public:
    VulkanMaterialConstantBuffer() = default;
    ~VulkanMaterialConstantBuffer();

    VulkanMaterialConstantBuffer(const VulkanMaterialConstantBuffer&) = delete;
    VulkanMaterialConstantBuffer& operator=(const VulkanMaterialConstantBuffer&) = delete;

    // PipelineのLayoutとDescriptor Setで同じ定義を使うための共通入口です。所有権は呼び出し側に移ります。
    static bool CreateSetLayout(VkDevice device, VkDescriptorSetLayout& outLayout);

    // 書き込み位置を先頭へ戻し、drawCount件の容量を確保します。0件なら何も生成しません。
    bool BeginFrame(const VulkanDevice& device, uint32_t slot, uint32_t slotCount, uint32_t drawCount);
    // 予約件数を超えた場合は、GPU使用中の領域を上書きせず失敗します。
    bool Write(uint32_t slot, const RHISceneMaterialConstants& constants,
        VkDescriptorSet& outDescriptorSet, uint32_t& outOffset);
    // GPU使用完了後、Device破棄より先に呼んでください。
    void Shutdown();

private:
    struct Slot
    {
        VkBuffer Buffer = VK_NULL_HANDLE;
        VkDeviceMemory Memory = VK_NULL_HANDLE;
        VkDescriptorSet DescriptorSet = VK_NULL_HANDLE;
        std::uint8_t* pMapped = nullptr;
        uint32_t Capacity = 0;
        // 現在のFrameで許可した件数です。Capacityに余裕があっても、予約漏れを検出します。
        uint32_t Reserved = 0;
        uint32_t Used = 0;
    };

    bool Init(const VulkanDevice& device, uint32_t slotCount);
    bool Allocate(Slot& slot, uint32_t drawCount);
    void Release(Slot& slot);

    VkDevice m_Device = VK_NULL_HANDLE;
    VkPhysicalDevice m_PhysicalDevice = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_SetLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_DescriptorPool = VK_NULL_HANDLE;
    // Dynamic Offsetの整列条件を満たす、1件あたりのbyte数です。
    uint32_t m_Stride = 0;
    std::vector<Slot> m_Slots;
};

} // namespace Raven
