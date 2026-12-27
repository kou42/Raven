#include "Raven/Platform/OpenGL/OpenGLVertexArray.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <memory>

namespace Raven
{

static GLenum ShaderDataTypeToOpenGLBaseType(ShaderDataType type)
{
    switch (type)
    {
    case ShaderDataType::Float:
    case ShaderDataType::Float2:
    case ShaderDataType::Float3:
    case ShaderDataType::Float4:
    case ShaderDataType::Mat3:
    case ShaderDataType::Mat4:
        return GL_FLOAT;

    case ShaderDataType::Int:
    case ShaderDataType::Int2:
    case ShaderDataType::Int3:
    case ShaderDataType::Int4:
        return GL_INT;

    case ShaderDataType::Bool:
        return GL_BOOL;
    }

    return 0;
}

OpenGLVertexArray::OpenGLVertexArray()
    : m_pOwnerWindow(glfwGetCurrentContext()), m_OwnerContext(OpenGLContext::GetCurrentIdentity()),
      m_IsTrackedContext(m_OwnerContext.IsLive())
{
    if (m_pOwnerWindow != nullptr && glGenVertexArrays != nullptr)
    {
        glGenVertexArrays(1, &m_RendererID);
    }
}

OpenGLVertexArray::~OpenGLVertexArray()
{
    if (IsUsable() == true)
    {
        glDeleteVertexArrays(1, &m_RendererID);
        return;
    }
    auto* pOwner = OpenGLContext::FindWindowForContext(m_OwnerContext);
    if (m_RendererID != 0 && pOwner != nullptr)
    {
        // VAOはshare groupではなく生成Contextに属します。
        auto* pPrevious = glfwGetCurrentContext();
        glfwMakeContextCurrent(pOwner);
        if (glfwGetCurrentContext() == pOwner)
        {
            glDeleteVertexArrays(1, &m_RendererID);
        }
        glfwMakeContextCurrent(pPrevious);
    }
}

bool OpenGLVertexArray::IsUsable() const
{
    return m_RendererID != 0 && glfwGetCurrentContext() == m_pOwnerWindow &&
        (m_IsTrackedContext == false || m_OwnerContext.IsLive());
}

void OpenGLVertexArray::Bind() const
{
    if (IsUsable() == true)
    {
        glBindVertexArray(m_RendererID);
    }
}

void OpenGLVertexArray::Unbind() const
{
    glBindVertexArray(0);
}

void OpenGLVertexArray::AddVertexBuffer(const Ref<VertexBuffer>& vertexBuffer)
{
    // 規約:
    // - VBO(GL_ARRAY_BUFFER) は「属性定義(glVertexAttribPointer)時」に現在の VAO へ取り込まれる。
    // - 必ず対象 VAO を Bind() してから、頂点属性の有効化とレイアウト設定を行う。
    if (IsUsable() == false || vertexBuffer == nullptr)
    {
        return;
    }
    Bind();
    vertexBuffer->Bind();

    const auto& layout = vertexBuffer->GetLayout();

    uint32_t index = 0;
    for (const auto& element : layout)
    {
        glEnableVertexAttribArray(index);

        glVertexAttribPointer(
            index,
            element.GetComponentCount(),
            ShaderDataTypeToOpenGLBaseType(element.Type),
            element.Normalized ? GL_TRUE : GL_FALSE,
            layout.GetStride(),
            reinterpret_cast<const void*>(static_cast<uintptr_t>(element.Offset))
        );

        index++;
    }

    m_VertexBuffers.push_back(vertexBuffer);
}

Ref<VertexArray> OpenGLVertexArray::CloneForCurrentContext() const
{
    if (glfwGetCurrentContext() == nullptr ||
        (m_IsTrackedContext && (m_OwnerContext.IsLive() == false ||
            m_OwnerContext.SharingDomain.lock() != OpenGLContext::GetCurrentIdentity().SharingDomain.lock())))
    {
        return nullptr;
    }

    // VBO/EBOは共有Contextで利用できても、属性定義とEBO Bindを保持するVAOは共有されません。
    // 現在のContextに新しいVAOを作り、元VAOのBuffer LayoutとIndex Bufferを再登録します。
    Ref<OpenGLVertexArray> clone = std::make_shared<OpenGLVertexArray>();
    if (clone->IsUsable() == false)
    {
        return nullptr;
    }
    for (const Ref<VertexBuffer>& vertexBuffer : m_VertexBuffers)
    {
        if (vertexBuffer != nullptr)
        {
            clone->AddVertexBuffer(vertexBuffer);
        }
    }
    if (m_IndexBuffer != nullptr)
    {
        clone->SetIndexBuffer(m_IndexBuffer);
    }
    return clone;
}

void OpenGLVertexArray::SetIndexBuffer(
    const Ref<IndexBuffer>& indexBuffer)
{
    // 規約:
    // - EBO(GL_ELEMENT_ARRAY_BUFFER) の bind は VAO 状態そのもの。
    // - EBO の関連付けはこの関数に一本化し、他所(バッファ生成時など)で
    //   GL_ELEMENT_ARRAY_BUFFER を bind しない。
    //   (他の VAO の EBO を意図せず上書きしないため)
    if (IsUsable() == false || indexBuffer == nullptr)
    {
        return;
    }
    Bind();
    indexBuffer->Bind();

    m_IndexBuffer = indexBuffer;
}

}
