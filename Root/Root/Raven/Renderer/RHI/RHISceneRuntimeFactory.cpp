#include "Raven/Renderer/RHI/RHISceneRuntimeFactory.h"

#include "Raven/Renderer/RHI/ISceneRuntime.h"
#include "Raven/Platform/DirectX12/DX12SceneRuntime.h"
#include "Raven/Platform/OpenGL/OpenGLSceneRuntime.h"
#include "Raven/Platform/Vulkan/VulkanSceneRuntime.h"

namespace Raven
{

Scope<ISceneRuntime> RHISceneRuntimeFactory::Create(RHIBackend backend)
{
    switch (backend)
    {
    case RHIBackend::OpenGL:
        return CreateScope<OpenGLSceneRuntime>();
    case RHIBackend::DirectX12:
        return CreateScope<DX12SceneRuntime>();
    case RHIBackend::Vulkan:
        return CreateScope<VulkanSceneRuntime>();
    case RHIBackend::DirectX11:
    case RHIBackend::None:
    default:
        // 未対応Backendを別APIへ暗黙fallbackさせないため、明示的にnullptrを返します。
        return nullptr;
    }
}

} // namespace Raven
