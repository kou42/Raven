#include "VulkanSceneRHITexture.h"

namespace Raven
{

bool VulkanSceneRHITexture::InitRenderTarget(const VulkanDevice& device,
    const RHITextureSpecification& specification, VkFormat nativeFormat)
{
    if ((specification.Format != RHITextureFormat::RGBA8 &&
            IsRHIFloatTextureFormat(specification.Format) == false) ||
        specification.Usage != RHITextureUsage::RenderTarget ||
        specification.GenerateMips == true ||
        specification.Width == 0u || specification.Height == 0u)
    {
        return false;
    }
    if (m_Texture.InitRenderTarget(device, specification.Width,
        specification.Height, nativeFormat,
        // R32Fの線形補間はVulkanの必須機能ではないため、共通契約で最近傍とします。
        specification.Format == RHITextureFormat::R32F ? VK_FILTER_NEAREST : VK_FILTER_LINEAR) == false)
    {
        return false;
    }
    m_Specification = specification;
    return true;
}

} // namespace Raven
