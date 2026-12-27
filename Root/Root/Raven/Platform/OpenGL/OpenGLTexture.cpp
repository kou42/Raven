#include "Raven/Platform/OpenGL/OpenGLTexture.h"

#include <glad/glad.h>

#include <iostream>

#include "Raven/Platform/OpenGL/RHI/OpenGLRHITexture.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/RHI/RHIDevice.h"

namespace Raven
{

namespace
{

RHITextureUsage ToRHITextureUsage(TextureUsage usage)
{
    switch (usage)
    {
    case TextureUsage::Sampled:
        return RHITextureUsage::Sampled;
    case TextureUsage::RenderTarget:
        return RHITextureUsage::RenderTarget;
    case TextureUsage::DepthStencil:
        return RHITextureUsage::DepthStencil;
    default:
        return RHITextureUsage::None;
    }
}

} // namespace

OpenGLTexture::OpenGLTexture(const TextureSpecification& specification)
    : m_Specification(specification)
{
    const RHITextureSpecification rhiSpecification = ToRHISpecification(specification);
    if (rhiSpecification.Format == RHITextureFormat::None
        || rhiSpecification.Usage == RHITextureUsage::None)
    {
        std::cerr << "OpenGLTexture creation failed. Unsupported Texture specification." << std::endl;
        return;
    }

    RHIDevice* device = RenderCommand::GetDevice();
    if (device == nullptr)
    {
        std::cerr << "OpenGLTexture creation failed. RHI device is not initialized." << std::endl;
        return;
    }

    // 既存Texture APIの寿命は維持しつつ、GPU Resource生成をRHIDeviceへ集約します。
    // これによりBridge自身がOpenGLRHITextureを直接生成せず、Backend選択をDevice境界へ閉じ込めます。
    m_RHITexture = device->CreateTexture(rhiSpecification);
}

OpenGLTexture::OpenGLTexture(const Ref<RHITexture>& texture)
    : m_RHITexture(texture)
{
    const auto& specification = texture->GetSpecification();
    m_Specification.Width = specification.Width;
    m_Specification.Height = specification.Height;
    m_Specification.Format = specification.Format;
    m_Specification.GenerateMips = specification.GenerateMips;
    switch (specification.Usage)
    {
    case RHITextureUsage::DepthStencil:
        m_Specification.Usage = TextureUsage::DepthStencil;
        break;
    case RHITextureUsage::RenderTarget:
        m_Specification.Usage = TextureUsage::RenderTarget;
        break;
    default:
        m_Specification.Usage = TextureUsage::Sampled;
        break;
    }
}

void OpenGLTexture::SetData(const void* data, std::size_t dataSize)
{
    if (m_RHITexture == nullptr)
    {
        std::cerr << "OpenGLTexture::SetData failed. RHI texture is not initialized." << std::endl;
        return;
    }

    m_RHITexture->SetData(data, dataSize);
}

bool OpenGLTexture::TrySetData(const void* data, std::size_t dataSize)
{
    if (m_RHITexture == nullptr)
    {
        return false;
    }
    return m_RHITexture->TrySetData(data, dataSize);
}

void OpenGLTexture::Bind(unsigned int slot) const
{
    const auto openGLTexture = std::dynamic_pointer_cast<OpenGLRHITexture>(m_RHITexture);
    if (openGLTexture == nullptr)
    {
        return;
    }

    // Texture::Bind互換APIはまだnative OpenGL bindingを必要とするため、
    // RHI Textureのnative handleへ触れる処理をPlatform/OpenGL境界内へ閉じ込めます。
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(GL_TEXTURE_2D, openGLTexture->GetRendererID());
}

void OpenGLTexture::Unbind() const
{
    glBindTexture(GL_TEXTURE_2D, 0);
}

unsigned int OpenGLTexture::GetID() const
{
    const auto openGLTexture = std::dynamic_pointer_cast<OpenGLRHITexture>(m_RHITexture);
    if (openGLTexture == nullptr)
    {
        return 0;
    }

    return openGLTexture->GetRendererID();
}

int OpenGLTexture::GetWidth() const
{
    return static_cast<int>(m_Specification.Width);
}

int OpenGLTexture::GetHeight() const
{
    return static_cast<int>(m_Specification.Height);
}

const TextureSpecification& OpenGLTexture::GetSpecification() const
{
    return m_Specification;
}

RHITextureSpecification OpenGLTexture::ToRHISpecification(const TextureSpecification& specification)
{
    RHITextureSpecification rhiSpecification{};
    rhiSpecification.Width = specification.Width;
    rhiSpecification.Height = specification.Height;
    rhiSpecification.Format = specification.Format;
    rhiSpecification.Usage = ToRHITextureUsage(specification.Usage);
    // 既存Texture APIではAttachmentのGenerateMipsは無視されていました。
    rhiSpecification.GenerateMips = specification.GenerateMips &&
        specification.Usage == TextureUsage::Sampled && specification.Format != TextureFormat::R32I;
    rhiSpecification.DebugName = "Legacy OpenGL Texture Bridge";
    return rhiSpecification;
}

}