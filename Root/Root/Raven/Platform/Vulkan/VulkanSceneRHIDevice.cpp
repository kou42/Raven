#include "VulkanSceneRHIDevice.h"

#include "VulkanOffscreenRenderTarget.h"

namespace Raven
{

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
    if (renderTarget->Init(m_Context.GetDevice(), m_Context.GetRenderPass(),
        m_Context.GetColorFormat(), specification,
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
