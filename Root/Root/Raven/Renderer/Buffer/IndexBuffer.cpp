#include "Raven/Renderer/Buffer/IndexBuffer.h"

#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Platform/OpenGL/OpenGLIndexBuffer.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIBuffer.h"

#include <limits>

namespace Raven
{

Ref<IndexBuffer> IndexBuffer::FromRHIBuffer(const Ref<RHIBuffer>& buffer)
{
    const auto native = std::dynamic_pointer_cast<OpenGLRHIBuffer>(buffer);
    if (native == nullptr || native->GetRendererID() == 0 ||
        buffer->GetSpecification().Usage != RHIBufferUsage::Index ||
        buffer->GetSpecification().Size % sizeof(uint32_t) != 0 ||
        buffer->GetSpecification().Size > (std::numeric_limits<uint32_t>::max)())
    {
        return nullptr;
    }
    return CreateRef<OpenGLIndexBuffer>(buffer);
}

Ref<IndexBuffer> IndexBuffer::Create(const uint32_t* indices, uint32_t count)
{
    switch (GetRHIBackend())
    {
    case RHIBackend::OpenGL:
        return CreateRef<OpenGLIndexBuffer>(indices, count);

    case RHIBackend::DirectX11:
    case RHIBackend::DirectX12:
    case RHIBackend::Vulkan:
    case RHIBackend::None:
    default:
        return nullptr;
    }
}

}
