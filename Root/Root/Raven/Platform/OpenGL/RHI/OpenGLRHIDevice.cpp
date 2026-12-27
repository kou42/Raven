#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIBuffer.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHITexture.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

namespace Raven
{

RHIBackend OpenGLRHIDevice::GetBackend() const
{
    return RHIBackend::OpenGL;
}

RHIContextIdentity OpenGLRHIDevice::GetIdentity() const
{
    return OpenGLContext::GetCurrentIdentity();
}

Ref<RHIBuffer> OpenGLRHIDevice::CreateBuffer(
    const RHIBufferSpecification& specification,
    const void* initialData)
{
    if (glfwGetCurrentContext() == nullptr || glad_glGenBuffers == nullptr || specification.Size == 0 ||
        specification.Usage == RHIBufferUsage::None)
    {
        return nullptr;
    }

    auto buffer = CreateRef<OpenGLRHIBuffer>(specification, initialData);
    if (buffer->GetRendererID() == 0)
    {
        return nullptr;
    }
    buffer->SetLifetime(GetIdentity());
    return buffer;
}

bool OpenGLRHIDevice::SupportsTexture(const RHITextureSpecification& specification) const
{
    if (GetRHITextureDataSize(specification.Format, specification.Width, specification.Height) == 0 ||
        specification.ColorSpace != RHITextureColorSpace::Linear)
    {
        return false;
    }
    const bool depth = specification.Format == RHITextureFormat::Depth24Stencil8;
    switch (specification.Usage)
    {
    case RHITextureUsage::Sampled:
        return depth == false &&
            (specification.Format != RHITextureFormat::R32I || specification.GenerateMips == false);
    case RHITextureUsage::RenderTarget:
        return depth == false && specification.GenerateMips == false;
    case RHITextureUsage::DepthStencil:
        return depth == true && specification.GenerateMips == false;
    default:
        return false;
    }
}

Ref<RHITexture> OpenGLRHIDevice::CreateTexture(
    const RHITextureSpecification& specification,
    const void* initialData,
    std::size_t initialDataSize)
{
    if (glfwGetCurrentContext() == nullptr || glad_glGenTextures == nullptr ||
        SupportsTexture(specification) == false)
    {
        return nullptr;
    }

    // Resource生成をDeviceへ集約することで、上位層はOpenGLTexture objectを直接生成せず、
    // 将来D3D12/Vulkan backendへ同じSpecificationを渡せる境界を維持します。
    auto texture = CreateRef<OpenGLRHITexture>(specification, initialData, initialDataSize);
    if (texture->GetRendererID() == 0)
    {
        return nullptr;
    }
    texture->SetLifetime(GetIdentity());
    return texture;
}

} // namespace Raven
