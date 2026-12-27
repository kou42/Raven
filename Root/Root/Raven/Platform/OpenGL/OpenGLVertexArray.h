#pragma once

#include "Raven/Renderer/Buffer/VertexArray.h"
#include "Raven/Renderer/RHI/RHIResource.h"

struct GLFWwindow;
//#include "../../Core/Base.h"

namespace Raven
{

// OpenGL固有のVAO実装はPlatform層へ閉じ込めます。
// Renderer/Buffer側はAPI非依存interfaceとfactoryだけを保持します。
class OpenGLVertexArray : public VertexArray
{
public:
    OpenGLVertexArray();
    virtual ~OpenGLVertexArray();

    virtual void Bind() const override;
    virtual void Unbind() const override;
    bool IsUsable() const override;

    virtual void AddVertexBuffer(const Ref<VertexBuffer>& vertexBuffer) override;

    virtual void SetIndexBuffer(const Ref<IndexBuffer>& indexBuffer) override;

    Ref<VertexArray> CloneForCurrentContext() const override;

    virtual const Ref<IndexBuffer>& GetIndexBuffer() const override
    {
        return m_IndexBuffer;
    }

private:
    uint32_t m_RendererID = 0;
    GLFWwindow* m_pOwnerWindow = nullptr;
    RHIContextIdentity m_OwnerContext;
    bool m_IsTrackedContext = false;

    std::vector<Ref<VertexBuffer>> m_VertexBuffers;
    Ref<IndexBuffer> m_IndexBuffer;
};

}