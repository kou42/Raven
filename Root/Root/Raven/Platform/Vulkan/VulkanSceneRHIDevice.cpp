#include "VulkanSceneRHIDevice.h"

#include "VulkanOffscreenRenderTarget.h"

namespace Raven
{

bool VulkanSceneRHIDevice::SupportsOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification) const
{
    return GetIdentity().IsLive() == true && VulkanOffscreenRenderTarget::SupportsSpecification(
        m_Context.GetDevice(), VulkanOffscreenRenderTarget::ToNativeColorFormat(
            specification.ColorFormat, m_Context.GetColorFormat()), specification);
}

Ref<RHIOffscreenRenderTarget>
VulkanSceneRHIDevice::CreateOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (GetIdentity().IsLive() == false ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
    {
        return nullptr;
    }

    auto renderTarget = CreateRef<VulkanOffscreenRenderTarget>();
    const VkFormat colorFormat = VulkanOffscreenRenderTarget::ToNativeColorFormat(
        specification.ColorFormat, m_Context.GetColorFormat());
    const VkRenderPass renderPass = IsRHIFloatTextureFormat(specification.ColorFormat) == true ?
        m_Context.GetFloatRenderPass(colorFormat, specification.EnableDepth) : m_Context.GetRenderPass();
    if (renderTarget->Init(m_Context.GetDevice(), renderPass, colorFormat, specification,
        m_Context.GetPickingRenderPass(), m_Context.GetFrameSlotCount()) == false)
    {
        return nullptr;
    }
    const auto color = std::dynamic_pointer_cast<VulkanSceneRHITexture>(
        renderTarget->GetColorAttachment());
    if (color == nullptr)
    {
        return nullptr;
    }

    // Texture descriptorとFramebuffer借用RenderPassの両方をContextの終了順へ登録します。
    renderTarget->SetLifetime(GetIdentity(), true, true);
    color->SetLifetime(GetIdentity(), true);
    m_Context.RegisterTexture(color);
    m_Context.RegisterOffscreenRenderTarget(renderTarget);
    return renderTarget;
}

} // namespace Raven
