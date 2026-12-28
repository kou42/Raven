#include "Raven/Renderer/RHI/ISceneRuntime.h"

#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"

namespace Raven
{

bool ISceneRuntime::CreateAuxiliaryUIWindow(Window& window)
{
    (void)window;
    return false;
}

void ISceneRuntime::DestroyAuxiliaryUIWindow(Window& window)
{
    (void)window;
}

RHIFrameResult ISceneRuntime::RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList)
{
    (void)window;
    (void)drawList;
    return RHIFrameResult::FatalError;
}

bool ISceneRuntime::SupportsSceneFrameCapture() const
{
    return false;
}

Ref<RHIOffscreenRenderTarget>
ISceneRuntime::CreateOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    (void)specification;
    return nullptr;
}

bool ISceneRuntime::CaptureMainSceneFrame()
{
    return false;
}

bool ISceneRuntime::BeginOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    return SupportsSceneFrameCapture() == true && renderTarget != nullptr;
}

void ISceneRuntime::DiscardOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    (void)renderTarget;
}

bool ISceneRuntime::CaptureOffscreenSceneFrame(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID)
{
    (void)renderTarget;
    (void)selectedEntityID;
    return false;
}

Ref<RHIComputeCommandEncoder> ISceneRuntime::CreateComputeCommandEncoder()
{
    return nullptr;
}

bool ISceneRuntime::RecordsDuringUpdate() const
{
    return false;
}

RHIFrameResult ISceneRuntime::BeginUpdate()
{
    return IsInitialized() == true ? RHIFrameResult::Success : RHIFrameResult::FatalError;
}

} // namespace Raven
