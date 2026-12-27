#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace Raven
{
class VulkanSwapChain;

// SwapChainのColor Attachmentを所有しないScene描画用RenderPass/Framebufferです。
// ImageView/FramebufferはSwapChain再生成前に破棄し、再生成後にInitし直します。
// Surfaceのnative形式とは分け、SwapChainのUNORM描画View形式でRenderPass/Pipelineを揃えます。
class VulkanSceneRenderTarget
{
public:
    VulkanSceneRenderTarget() = default;
    ~VulkanSceneRenderTarget();

    VulkanSceneRenderTarget(const VulkanSceneRenderTarget&) = delete;
    VulkanSceneRenderTarget& operator=(const VulkanSceneRenderTarget&) = delete;

    bool Init(VkDevice device, VkPhysicalDevice physicalDevice, const VulkanSwapChain& swapChain);
    // SwapChainなしのGPU統合テストでも同じAttachment/同期契約を使います。
    // 返されたRenderPassは呼び出し側がGPU完了後に破棄します。
    static VkRenderPass CreateEntityPickingRenderPass(VkDevice device);
    bool Begin(VkCommandBuffer commandBuffer, uint32_t imageIndex,
        const VkClearColorValue& clearColor, bool preserveContents = false) const;
    void End(VkCommandBuffer commandBuffer) const;
    void Shutdown();

    VkFormat GetDepthFormat() const { return m_DepthFormat; }
    VkRenderPass GetRenderPass() const { return m_RenderPass; }
    VkRenderPass GetPickingRenderPass() const { return m_PickingRenderPass; }
    // R16F/R32Fのoff-screen Target用です。対象外の形式ではVK_NULL_HANDLEを返します。
    VkRenderPass GetFloatRenderPass(VkFormat colorFormat, bool hasDepth) const;
    bool IsValid() const
    {
        return m_Device != VK_NULL_HANDLE &&
            m_RenderPass != VK_NULL_HANDLE &&
            m_ResumeRenderPass != VK_NULL_HANDLE &&
            m_Framebuffers.empty() == false;
    }

private:
    VkDevice m_Device = VK_NULL_HANDLE;
    VkFormat m_DepthFormat = VK_FORMAT_UNDEFINED;
    std::vector<VkImage> m_DepthImages;
    std::vector<VkDeviceMemory> m_DepthMemories;
    std::vector<VkImageView> m_DepthViews;
    VkRenderPass m_RenderPass = VK_NULL_HANDLE;
    // off-screen描画後はSwapChainのScene色を維持してUI描画へ戻るため、
    // AttachmentをLOADする互換RenderPassを分けて所有します。
    VkRenderPass m_ResumeRenderPass = VK_NULL_HANDLE;
    VkRenderPass m_PickingRenderPass = VK_NULL_HANDLE;
    struct FloatRenderPass
    {
        VkFormat ColorFormat = VK_FORMAT_UNDEFINED;
        bool HasDepth = false;
        VkRenderPass Handle = VK_NULL_HANDLE;
    };
    std::vector<FloatRenderPass> m_FloatRenderPasses;
    VkExtent2D m_Extent{};
    std::vector<VkImageView> m_ImageViews;
    std::vector<VkFramebuffer> m_Framebuffers;
};
} // namespace Raven
