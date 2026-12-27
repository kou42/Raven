#include "VulkanSceneRenderTarget.h"

#include "VulkanSwapChain.h"

#include <array>

namespace Raven
{
VulkanSceneRenderTarget::~VulkanSceneRenderTarget()
{
    Shutdown();
}

bool VulkanSceneRenderTarget::Init(VkDevice device, VkPhysicalDevice physicalDevice,
    const VulkanSwapChain& swapChain)
{
    Shutdown();
    if (device == VK_NULL_HANDLE || physicalDevice == VK_NULL_HANDLE ||
        swapChain.IsValid() == false ||
        swapChain.GetImageFormat() == VK_FORMAT_UNDEFINED)
    {
        return false;
    }

    m_Device = device;
    m_Extent = swapChain.GetExtent();
    VkFormatProperties depthProperties{};
    vkGetPhysicalDeviceFormatProperties(physicalDevice, VK_FORMAT_D32_SFLOAT,
        &depthProperties);
    if ((depthProperties.optimalTilingFeatures &
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) == 0)
    {
        Shutdown();
        return false;
    }
    m_DepthFormat = VK_FORMAT_D32_SFLOAT;
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memoryProperties);

    // Layout遷移はVulkanFrameRendererが行うため、RenderPass内ではColor Attachmentの
    // Layoutを変えません。初回FrameのUNDEFINEDも外側のBarrierで処理します。
    VkAttachmentDescription colorAttachment{};
    // Surfaceのnative形式と描画形式は別です。SRGB fallbackでもUNORM Attachmentを使い、
    // Scene/UIの表示用値に自動encodeが重なる明るさの不具合を防ぎます。
    // 後で生成するImageViewとPipelineにも同じ形式を渡し、clearとBlendを含めて契約を揃えます。
    colorAttachment.format = swapChain.GetColorAttachmentFormat();
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = m_DepthFormat;
    depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    // off-screen描画後のResume RenderPassでLOADするため、最初のPass終了時に保持します。
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference depthReference{};
    depthReference.attachment = 1;
    depthReference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;
    subpass.pDepthStencilAttachment = &depthReference;

    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    std::array<VkAttachmentDescription, 2> attachments = {
        colorAttachment, depthAttachment
    };
    renderPassInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
    renderPassInfo.pAttachments = attachments.data();
    // ColorはFrameRendererのBarrierから引き継ぎ、Depthは各RenderPassでClearします。
    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask = dependency.srcStageMask;
    dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependency.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies = &dependency;
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    if (vkCreateRenderPass(m_Device, &renderPassInfo, nullptr, &m_RenderPass) != VK_SUCCESS)
    {
        Shutdown();
        return false;
    }

    // Graphics Pipeline互換性を維持したまま、off-screen Pass中断前の
    // SwapChain Color/DepthをLOADしてRaven UI描画へ復帰します。
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    if (vkCreateRenderPass(m_Device, &renderPassInfo, nullptr,
        &m_ResumeRenderPass) != VK_SUCCESS)
    {
        Shutdown();
        return false;
    }

    m_PickingRenderPass = CreateEntityPickingRenderPass(m_Device);
    if (m_PickingRenderPass == VK_NULL_HANDLE)
    {
        Shutdown();
        return false;
    }

    // 途中の値を持つTarget用です。Load/Storeと同期はColor Passと同じで、形式とDepthの有無だけが異なります。
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    for (const VkFormat format : { VK_FORMAT_R16_SFLOAT, VK_FORMAT_R32_SFLOAT })
    {
        for (const bool hasDepth : { false, true })
        {
            attachments[0].format = format;
            renderPassInfo.attachmentCount = hasDepth == true ? 2u : 1u;
            subpass.pDepthStencilAttachment = hasDepth == true ? &depthReference : nullptr;
            FloatRenderPass renderPass{ format, hasDepth, VK_NULL_HANDLE };
            if (vkCreateRenderPass(m_Device, &renderPassInfo, nullptr, &renderPass.Handle) != VK_SUCCESS)
            {
                Shutdown();
                return false;
            }
            m_FloatRenderPasses.push_back(renderPass);
        }
    }

    // Image数はSurfaceにより変わるため、SwapChainの実Image数から生成します。
    for (VkImage image : swapChain.GetImages())
    {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        // 実際の書き込み時の色変換を決めるViewです。GetImageFormat()へ戻すとnative SRGBの
        // 自動encodeが復活するため、上のRenderPassと同じAttachment形式を使います。
        viewInfo.format = swapChain.GetColorAttachmentFormat();
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;

        VkImageView imageView = VK_NULL_HANDLE;
        if (vkCreateImageView(m_Device, &viewInfo, nullptr, &imageView) != VK_SUCCESS)
        {
            Shutdown();
            return false;
        }
        m_ImageViews.push_back(imageView);

        // SwapChain ImageごとにDepthを分離し、Frame間の同時使用を避けます。
        VkImageCreateInfo depthInfo{};
        depthInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        depthInfo.imageType = VK_IMAGE_TYPE_2D;
        depthInfo.format = m_DepthFormat;
        depthInfo.extent = {m_Extent.width, m_Extent.height, 1};
        depthInfo.mipLevels = 1;
        depthInfo.arrayLayers = 1;
        depthInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        depthInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        depthInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        depthInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        depthInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImage depthImage = VK_NULL_HANDLE;
        if (vkCreateImage(m_Device, &depthInfo, nullptr, &depthImage) != VK_SUCCESS)
        {
            Shutdown();
            return false;
        }
        m_DepthImages.push_back(depthImage);

        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(m_Device, depthImage, &requirements);
        uint32_t memoryIndex = UINT32_MAX;
        for (uint32_t index = 0; index < memoryProperties.memoryTypeCount; ++index)
        {
            if ((requirements.memoryTypeBits & (1u << index)) != 0 &&
                (memoryProperties.memoryTypes[index].propertyFlags &
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0)
            {
                memoryIndex = index;
                break;
            }
        }
        if (memoryIndex == UINT32_MAX)
        {
            Shutdown();
            return false;
        }
        VkMemoryAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = memoryIndex;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        if (vkAllocateMemory(m_Device, &allocation, nullptr, &memory) != VK_SUCCESS)
        {
            Shutdown();
            return false;
        }
        m_DepthMemories.push_back(memory);
        if (vkBindImageMemory(m_Device, depthImage, memory, 0) != VK_SUCCESS)
        {
            Shutdown();
            return false;
        }
        VkImageViewCreateInfo depthViewInfo{};
        depthViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        depthViewInfo.image = depthImage;
        depthViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        depthViewInfo.format = m_DepthFormat;
        depthViewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        depthViewInfo.subresourceRange.levelCount = 1;
        depthViewInfo.subresourceRange.layerCount = 1;
        VkImageView depthView = VK_NULL_HANDLE;
        if (vkCreateImageView(m_Device, &depthViewInfo, nullptr, &depthView) != VK_SUCCESS)
        {
            Shutdown();
            return false;
        }
        m_DepthViews.push_back(depthView);
        const std::array<VkImageView, 2> framebufferAttachments = {
            m_ImageViews.back(), m_DepthViews.back()
        };
        VkFramebufferCreateInfo framebufferInfo{};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = m_RenderPass;
        framebufferInfo.attachmentCount = static_cast<uint32_t>(framebufferAttachments.size());
        framebufferInfo.pAttachments = framebufferAttachments.data();
        framebufferInfo.width = m_Extent.width;
        framebufferInfo.height = m_Extent.height;
        framebufferInfo.layers = 1;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        if (vkCreateFramebuffer(m_Device, &framebufferInfo, nullptr, &framebuffer) != VK_SUCCESS)
        {
            Shutdown();
            return false;
        }
        m_Framebuffers.push_back(framebuffer);
    }
    return IsValid();
}

bool VulkanSceneRenderTarget::Begin(
    VkCommandBuffer commandBuffer, uint32_t imageIndex,
    const VkClearColorValue& clearColor, bool preserveContents) const
{
    if (IsValid() == false || commandBuffer == VK_NULL_HANDLE ||
        imageIndex >= m_Framebuffers.size())
    {
        return false;
    }

    std::array<VkClearValue, 2> clears{};
    clears[0].color = clearColor;
    clears[1].depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    beginInfo.renderPass = preserveContents == true ?
        m_ResumeRenderPass : m_RenderPass;
    beginInfo.framebuffer = m_Framebuffers[imageIndex];
    beginInfo.renderArea.extent = m_Extent;
    beginInfo.clearValueCount = preserveContents == true ?
        0u : static_cast<uint32_t>(clears.size());
    beginInfo.pClearValues = preserveContents == true ? nullptr : clears.data();
    vkCmdBeginRenderPass(commandBuffer, &beginInfo, VK_SUBPASS_CONTENTS_INLINE);
    return true;
}

VkRenderPass VulkanSceneRenderTarget::GetFloatRenderPass(VkFormat colorFormat, bool hasDepth) const
{
    for (const FloatRenderPass& renderPass : m_FloatRenderPasses)
    {
        if (renderPass.ColorFormat == colorFormat && renderPass.HasDepth == hasDepth)
        {
            return renderPass.Handle;
        }
    }
    return VK_NULL_HANDLE;
}

VkRenderPass VulkanSceneRenderTarget::CreateEntityPickingRenderPass(VkDevice device)
{
    std::array<VkAttachmentDescription, 2> attachments{};
    attachments[0].format = VK_FORMAT_R32_SINT;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    attachments[1] = attachments[0];
    attachments[1].format = VK_FORMAT_D32_SFLOAT;
    // Colorで確定したDepthを引き継ぎ、透明物もPicking内で最前面だけを残します。
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference color = { 0u, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    const VkAttachmentReference depth = { 1u, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1u;
    subpass.pColorAttachments = &color;
    subpass.pDepthStencilAttachment = &depth;
    std::array<VkSubpassDependency, 2> dependencies{};
    // Color PassのDepth書き込みと、前回PickingのCopy読み取りを今回のAttachment使用より前に完了させます。
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0u;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_TRANSFER_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    // RenderPass終端のImage Layout遷移を、要求Pixelのコピーへ公開します。
    dependencies[1].srcSubpass = 0u;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = static_cast<uint32_t>(attachments.size());
    info.pAttachments = attachments.data();
    info.subpassCount = 1u;
    info.pSubpasses = &subpass;
    info.dependencyCount = static_cast<uint32_t>(dependencies.size());
    info.pDependencies = dependencies.data();
    VkRenderPass renderPass = VK_NULL_HANDLE;
    if (device == VK_NULL_HANDLE || vkCreateRenderPass(device, &info, nullptr, &renderPass) != VK_SUCCESS)
    {
        return VK_NULL_HANDLE;
    }
    return renderPass;
}

void VulkanSceneRenderTarget::End(VkCommandBuffer commandBuffer) const
{
    if (commandBuffer != VK_NULL_HANDLE)
    {
        vkCmdEndRenderPass(commandBuffer);
    }
}

void VulkanSceneRenderTarget::Shutdown()
{
    if (m_Device != VK_NULL_HANDLE)
    {
        // 呼び出し元はSwapChain Resize前にGPU完了を保証します。
        for (VkFramebuffer framebuffer : m_Framebuffers)
        {
            vkDestroyFramebuffer(m_Device, framebuffer, nullptr);
        }
        for (VkImageView imageView : m_ImageViews)
        {
            vkDestroyImageView(m_Device, imageView, nullptr);
        }
        for (VkImageView depthView : m_DepthViews)
        {
            vkDestroyImageView(m_Device, depthView, nullptr);
        }
        for (VkImage depthImage : m_DepthImages)
        {
            vkDestroyImage(m_Device, depthImage, nullptr);
        }
        for (VkDeviceMemory memory : m_DepthMemories)
        {
            vkFreeMemory(m_Device, memory, nullptr);
        }
        if (m_RenderPass != VK_NULL_HANDLE)
        {
            vkDestroyRenderPass(m_Device, m_RenderPass, nullptr);
        }
        if (m_PickingRenderPass != VK_NULL_HANDLE)
        {
            vkDestroyRenderPass(m_Device, m_PickingRenderPass, nullptr);
        }
        for (const FloatRenderPass& renderPass : m_FloatRenderPasses)
        {
            vkDestroyRenderPass(m_Device, renderPass.Handle, nullptr);
        }
        if (m_ResumeRenderPass != VK_NULL_HANDLE)
        {
            vkDestroyRenderPass(m_Device, m_ResumeRenderPass, nullptr);
        }
    }
    m_DepthViews.clear();
    m_DepthImages.clear();
    m_DepthMemories.clear();
    m_DepthFormat = VK_FORMAT_UNDEFINED;
    m_Framebuffers.clear();
    m_ImageViews.clear();
    m_RenderPass = VK_NULL_HANDLE;
    m_ResumeRenderPass = VK_NULL_HANDLE;
    m_PickingRenderPass = VK_NULL_HANDLE;
    m_FloatRenderPasses.clear();
    m_Device = VK_NULL_HANDLE;
    m_Extent = {};
}
} // namespace Raven
