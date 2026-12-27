#include "Raven/Platform/OpenGL/RHI/OpenGLRHIBuffer.h"

#include "Raven/Platform/OpenGL/OpenGLContext.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>

namespace Raven
{
namespace
{
GLenum ToOpenGLBufferUsage(RHIMemoryUsage usage)
{
    switch (usage)
    {
    case RHIMemoryUsage::Static:
        return GL_STATIC_DRAW;
    case RHIMemoryUsage::Dynamic:
        return GL_DYNAMIC_DRAW;
    }

    return GL_STATIC_DRAW;
}
} // namespace

OpenGLRHIBuffer::OpenGLRHIBuffer(
    const RHIBufferSpecification& specification,
    const void* initialData)
    : m_Specification(specification), m_pCreationContext(glfwGetCurrentContext())
{
    if (glGetError() != GL_NO_ERROR)
    {
        return;
    }
    glGenBuffers(1, &m_RendererID);
    if (m_RendererID == 0)
    {
        return;
    }

    // GL_COPY_WRITE_BUFFERはVAO状態へ影響しない汎用Buffer targetです。
    // Index Buffer生成時にGL_ELEMENT_ARRAY_BUFFERへ直接bindすると現在のVAO状態を書き換えるため、
    // Resource生成・更新では用途に関係なくこのtargetを使用します。
    glBindBuffer(GL_COPY_WRITE_BUFFER, m_RendererID);
    glBufferData(
        GL_COPY_WRITE_BUFFER,
        static_cast<GLsizeiptr>(m_Specification.Size),
        initialData,
        ToOpenGLBufferUsage(m_Specification.MemoryUsage));
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    if (glGetError() != GL_NO_ERROR)
    {
        glDeleteBuffers(1, &m_RendererID);
        m_RendererID = 0;
    }
}

OpenGLRHIBuffer::~OpenGLRHIBuffer()
{
    if (m_RendererID != 0)
    {
        const OpenGLResourceReleaseContext release(*this);
        if (release.IsUsable() == true)
        {
            glDeleteBuffers(1, &m_RendererID);
        }
        m_RendererID = 0;
    }
}

bool OpenGLRHIBuffer::TrySetData(
    const void* data, std::size_t size, std::size_t offset)
{
    if (m_RendererID == 0 || data == nullptr || size == 0 ||
        OpenGLContext::CanUseResource(*this) == false)
    {
        return false;
    }

    // Buffer範囲外への書き込みはGraphics APIへ渡しません。
    // subtraction形式で検証し、offset + sizeの整数overflowも避けます。
    if (offset > m_Specification.Size || size > m_Specification.Size - offset)
    {
        return false;
    }

    if (glGetError() != GL_NO_ERROR)
    {
        return false;
    }
    glBindBuffer(GL_COPY_WRITE_BUFFER, m_RendererID);
    glBufferSubData(
        GL_COPY_WRITE_BUFFER,
        static_cast<GLintptr>(offset),
        static_cast<GLsizeiptr>(size),
        data);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    return glGetError() == GL_NO_ERROR;
}

const RHIBufferSpecification& OpenGLRHIBuffer::GetSpecification() const
{
    return m_Specification;
}

bool OpenGLRHIBuffer::TryResize(std::size_t size, const void* data)
{
    if (m_RendererID == 0 || size == 0 || OpenGLContext::CanUseResource(*this) == false)
    {
        return false;
    }

    if (size == m_Specification.Size)
    {
        if (data != nullptr)
        {
            return TrySetData(data, size);
        }
        return true;
    }

    if (glGetError() != GL_NO_ERROR)
    {
        return false;
    }
    // OpenGL object名を維持したままstorageだけを再確保します。
    // GL_COPY_WRITE_BUFFERを使うことで、現在bind中のVAOが保持するEBO関連付けも変更しません。
    glBindBuffer(GL_COPY_WRITE_BUFFER, m_RendererID);
    glBufferData(
        GL_COPY_WRITE_BUFFER,
        static_cast<GLsizeiptr>(size),
        data,
        ToOpenGLBufferUsage(m_Specification.MemoryUsage));
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    if (glGetError() != GL_NO_ERROR)
    {
        return false;
    }

    m_Specification.Size = size;
    return true;
}

bool OpenGLRHIBuffer::CanBindInScene() const
{
    // Window管理下はsharing domainを比較し、外部Contextでは同一Contextだけを許可します。
    return GetRendererID() != 0 && (HasLifetime() ||
        (m_pCreationContext != nullptr && glfwGetCurrentContext() == m_pCreationContext));
}

std::uint32_t OpenGLRHIBuffer::GetRendererID() const
{
    return OpenGLContext::CanUseResource(*this) ? m_RendererID : 0;
}

} // namespace Raven
