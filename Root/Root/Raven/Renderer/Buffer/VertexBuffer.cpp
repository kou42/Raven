#include "Raven/Renderer/Buffer/VertexBuffer.h"

#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Platform/OpenGL/OpenGLVertexBuffer.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIBuffer.h"

#include <limits>

namespace Raven
{

Ref<VertexBuffer> VertexBuffer::FromRHIBuffer(const Ref<RHIBuffer>& buffer)
{
    const auto native = std::dynamic_pointer_cast<OpenGLRHIBuffer>(buffer);
    if (native == nullptr || native->GetRendererID() == 0 ||
        buffer->GetSpecification().Usage != RHIBufferUsage::Vertex ||
        buffer->GetSpecification().Size > (std::numeric_limits<uint32_t>::max)())
    {
        return nullptr;
    }
    return CreateRef<OpenGLVertexBuffer>(buffer);
}

Ref<VertexBuffer> VertexBuffer::Create(const float* vertices, uint32_t size)
{
    switch (GetRHIBackend())
    {
    case RHIBackend::OpenGL:
        return CreateRef<OpenGLVertexBuffer>(vertices, size);

    case RHIBackend::DirectX11:
    case RHIBackend::DirectX12:
    case RHIBackend::Vulkan:
    case RHIBackend::None:
    default:
        return nullptr;
    }
}

}
