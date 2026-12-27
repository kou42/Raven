#include "Raven/Platform/OpenGL/RHI/OpenGLRHITexture.h"

#include <limits>

#include "Raven/Platform/OpenGL/OpenGLContext.h"

#include <glad/glad.h>

namespace Raven
{
namespace
{

struct OpenGLTextureFormatInfo
{
    GLint InternalFormat = GL_NONE;
    GLenum DataFormat = GL_NONE;
    GLenum DataType = GL_NONE;
};

OpenGLTextureFormatInfo ToOpenGLTextureFormat(RHITextureFormat format)
{
    switch (format)
    {
    case RHITextureFormat::R8:
        return { GL_R8, GL_RED, GL_UNSIGNED_BYTE };
    case RHITextureFormat::RGB8:
        return { GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE };
    case RHITextureFormat::RGBA8:
        return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE };
    case RHITextureFormat::R32I:
        return { GL_R32I, GL_RED_INTEGER, GL_INT };
    case RHITextureFormat::R16F:
        return { GL_R16F, GL_RED, GL_HALF_FLOAT };
    case RHITextureFormat::R32F:
        return { GL_R32F, GL_RED, GL_FLOAT };
    case RHITextureFormat::Depth24Stencil8:
        return { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 };
    case RHITextureFormat::None:
    default:
        return {};
    }
}

// CPU Assetは各行が密に詰まっているため、RGB8/R8の行幅が4の倍数でなくても
// Driverが行末にpaddingを足さないようにします。
class ScopedUnpackAlignment
{
public:
    ScopedUnpackAlignment()
    {
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &m_Previous);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    }

    ~ScopedUnpackAlignment()
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, m_Previous);
    }

private:
    GLint m_Previous = 4;
};

} // namespace

OpenGLRHITexture::OpenGLRHITexture(
    const RHITextureSpecification& specification,
    const void* initialData,
    std::size_t initialDataSize)
    : m_Specification(specification)
{
    Invalidate(initialData, initialDataSize);
}

OpenGLRHITexture::~OpenGLRHITexture()
{
    if (m_RendererID != 0)
    {
        const OpenGLResourceReleaseContext release(*this);
        if (release.IsUsable() == true)
        {
            glDeleteTextures(1, &m_RendererID);
        }
        m_RendererID = 0;
    }
}

void OpenGLRHITexture::SetData(const void* data, std::size_t dataSize)
{
    (void)TrySetData(data, dataSize);
}

bool OpenGLRHITexture::TrySetData(const void* data, std::size_t dataSize)
{
    if (data == nullptr || m_RendererID == 0 || OpenGLContext::CanUseResource(*this) == false)
    {
        return false;
    }

    const std::size_t requiredSize = GetRHITextureDataSize(
        m_Specification.Format, m_Specification.Width, m_Specification.Height);
    if (requiredSize == 0 || dataSize != requiredSize ||
        m_Specification.Usage == RHITextureUsage::DepthStencil)
    {
        return false;
    }

    const OpenGLTextureFormatInfo format = ToOpenGLTextureFormat(m_Specification.Format);
    if (format.DataFormat == GL_NONE)
    {
        return false;
    }

    if (glGetError() != GL_NO_ERROR)
    {
        return false;
    }
    glBindTexture(GL_TEXTURE_2D, m_RendererID);
    const ScopedUnpackAlignment unpack;
    glTexSubImage2D(
        GL_TEXTURE_2D,
        0,
        0,
        0,
        static_cast<GLsizei>(m_Specification.Width),
        static_cast<GLsizei>(m_Specification.Height),
        format.DataFormat,
        format.DataType,
        data);

    if (m_Specification.GenerateMips == true)
    {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    // OpenGLのerror flagはContext共有状態です。既存エラーを誤帰属しないよう、
    // この呼び出し開始時にエラーがある場合は転送を実行せず失敗とします。
    return glGetError() == GL_NO_ERROR;
}

const RHITextureSpecification& OpenGLRHITexture::GetSpecification() const
{
    return m_Specification;
}

unsigned int OpenGLRHITexture::GetRendererID() const
{
    return OpenGLContext::CanUseResource(*this) ? m_RendererID : 0;
}

void OpenGLRHITexture::Invalidate(const void* initialData, std::size_t initialDataSize)
{
    const OpenGLTextureFormatInfo format = ToOpenGLTextureFormat(m_Specification.Format);
    const std::size_t requiredSize = GetRHITextureDataSize(
        m_Specification.Format, m_Specification.Width, m_Specification.Height);
    const auto maxExtent = static_cast<std::uint32_t>((std::numeric_limits<GLsizei>::max)());
    if (requiredSize == 0 || format.InternalFormat == GL_NONE ||
        m_Specification.Width > maxExtent || m_Specification.Height > maxExtent ||
        (initialData != nullptr ? initialDataSize != requiredSize : initialDataSize != 0) ||
        glGetError() != GL_NO_ERROR)
    {
        return;
    }

    glGenTextures(1, &m_RendererID);
    if (m_RendererID == 0)
    {
        return;
    }
    glBindTexture(GL_TEXTURE_2D, m_RendererID);

    // R32Fの線形補間はVulkan/DX12で必須機能ではないため、全Backendで最近傍へ揃えます。
    const bool nearest = m_Specification.Format == RHITextureFormat::R32I ||
        m_Specification.Format == RHITextureFormat::R32F;
    const bool useMips = m_Specification.GenerateMips && initialData != nullptr;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
        nearest ? GL_NEAREST : (useMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, nearest ? GL_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    const ScopedUnpackAlignment unpack;
    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        format.InternalFormat,
        static_cast<GLsizei>(m_Specification.Width),
        static_cast<GLsizei>(m_Specification.Height),
        0,
        format.DataFormat,
        format.DataType,
        initialData);

    if (useMips == true)
    {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    if (glGetError() != GL_NO_ERROR)
    {
        glDeleteTextures(1, &m_RendererID);
        m_RendererID = 0;
    }
}

} // namespace Raven
