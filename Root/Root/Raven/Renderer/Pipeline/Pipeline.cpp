#include "Raven/Renderer/Pipeline/Pipeline.h"

#include <cassert>

#include "Raven/Renderer/RHI/RHITypes.h"

namespace Raven
{

Ref<Pipeline> Pipeline::Create(const PipelineSpecification& specification)
{
    switch (GetRHIBackend())
    {
    case RHIBackend::DirectX11:
        assert(false && "RHI Backend is not implemented");
        return nullptr;

    case RHIBackend::OpenGL:
    case RHIBackend::DirectX12:
    case RHIBackend::Vulkan:
        return CreateRef<SpecificationPipeline>(specification);

    case RHIBackend::None:
    default:
        assert(false && "RHI Backend is None");
        return nullptr;
    }
}

}