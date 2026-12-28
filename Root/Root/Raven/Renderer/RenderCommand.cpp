#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHITypes.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHICommandList.h"
#include "Raven/Platform/OpenGL/RHI/OpenGLRHIDevice.h"

namespace Raven
{

// GPU Resource生成はDevice、描画命令はCommandListへ責務を分離します。
Scope<RHIDevice> RenderCommand::s_Device = nullptr;
Scope<RHICommandList> RenderCommand::s_CommandList = nullptr;
RHISceneFrameLifecycle* RenderCommand::s_pSceneFrame = nullptr;

bool RenderCommand::TryInit(RHIBackend backend)
{
    // 再初期化時は旧Backendの参照を先に破棄し、異なるAPIのResourceを混在させません。
    Shutdown();

    // DX12/VulkanはRHICommandListを使わず、Scene RuntimeがContextとDeviceを
    // 同じ所有境界で管理します。ここで別のDeviceを生成すると二重になるため、未対応とします。
    if (backend != RHIBackend::OpenGL)
    {
        return false;
    }
    s_Device = CreateScope<OpenGLRHIDevice>();
    s_CommandList = CreateScope<OpenGLRHICommandList>();

    // Graphics ContextはApplication/Platform層で既に生成済みです。
    // CommandList::Init()ではBackend固有の初期描画stateだけを設定します。
    s_CommandList->Init();
    return true;
}

void RenderCommand::Shutdown()
{
    s_CommandList.reset();
    s_Device.reset();
}

bool RenderCommand::BeginOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4])
{
    return s_CommandList != nullptr &&
        s_CommandList->BeginOffscreenRenderTarget(renderTarget, clearColor);
}

bool RenderCommand::EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    return s_CommandList != nullptr && s_CommandList->EndOffscreenRenderTarget(renderTarget);
}

bool RenderCommand::IsOffscreenRenderTargetActive()
{
    return s_CommandList != nullptr && s_CommandList->IsOffscreenRenderTargetActive();
}

void RenderCommand::BindDefaultRenderTarget()
{
    if (s_CommandList == nullptr)
    {
        assert(s_CommandList);
        return;
    }

    s_CommandList->BindDefaultRenderTarget();
}

RHIRenderTargetState RenderCommand::CaptureRenderTargetState()
{
    if (s_CommandList == nullptr)
    {
        assert(s_CommandList);
        return {};
    }

    return s_CommandList->CaptureRenderTargetState();
}

void RenderCommand::RestoreRenderTargetState(const RHIRenderTargetState& state)
{
    if (s_CommandList == nullptr)
    {
        assert(s_CommandList);
        return;
    }

    s_CommandList->RestoreRenderTargetState(state);
}

void RenderCommand::SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    if (s_CommandList == nullptr)
    {
        assert(s_CommandList);
        return;
    }

    // 上位RendererはGraphics API固有のViewport命令を発行せず、CommandListへ委譲します。
    s_CommandList->SetViewport(x, y, width, height);
}

RHIViewport RenderCommand::GetViewport()
{
    if (s_CommandList == nullptr)
    {
        assert(s_CommandList);
        return {};
    }

    // Physics Debug Overlay等が現在の描画領域を取得する際も、GL_VIEWPORTへ直接依存させません。
    return s_CommandList->GetViewport();
}

void RenderCommand::SetClearColor(float r, float g, float b, float a)
{
    if (s_CommandList == nullptr)
    {
        assert(s_CommandList);
        return;
    }

    s_CommandList->SetClearColor(r, g, b, a);
}

void RenderCommand::Clear()
{
    if (s_CommandList == nullptr)
    {
        return;
    }

    s_CommandList->Clear();
}

RHIDevice* RenderCommand::GetDevice()
{
    // 所有権はRenderCommandが保持し、呼び出し側へは非所有pointerだけを公開します。
    return s_Device.get();
}

Scope<RHISceneCommandList> RenderCommand::CreateSceneCommandList(RHISceneFrameLifecycle& frame)
{
    auto* pFrame = dynamic_cast<OpenGLSceneFrameLifecycle*>(&frame);
    auto* pDevice = dynamic_cast<OpenGLRHIDevice*>(GetDevice());
    auto* pState = dynamic_cast<OpenGLRHICommandList*>(s_CommandList.get());
    if (pFrame == nullptr || pDevice == nullptr || pState == nullptr)
    {
        return nullptr;
    }
    return CreateScope<OpenGLSceneCommandList>(*pFrame, *pDevice, pState->GetOffscreenPass());
}

RHISceneFrameLifecycle* RenderCommand::SetSceneFrame(RHISceneFrameLifecycle* pFrame)
{
    return std::exchange(s_pSceneFrame, pFrame);
}

bool RenderCommand::HasSceneFrame()
{
    return s_pSceneFrame != nullptr;
}

RHIViewport RenderCommand::GetSceneFrameViewport()
{
    const auto* pFrame = dynamic_cast<const OpenGLSceneFrameLifecycle*>(s_pSceneFrame);
    if (pFrame == nullptr)
    {
        return {};
    }
    const Window& window = pFrame->GetWindow();
    return { 0, 0, window.GetFramebufferWidth(), window.GetFramebufferHeight() };
}

bool RenderCommand::CanRecordScene()
{
    if (s_pSceneFrame == nullptr)
    {
        return false;
    }
    const auto commands = CreateSceneCommandList(*s_pSceneFrame);
    const auto* pCommands = dynamic_cast<const OpenGLSceneCommandList*>(commands.get());
    return pCommands != nullptr && pCommands->CanBeginRecording();
}

bool RenderCommand::RecordScene(const std::function<bool(RHISceneCommandList&)>& record)
{
    auto* pFrame = dynamic_cast<OpenGLSceneFrameLifecycle*>(s_pSceneFrame);
    const auto commands = pFrame != nullptr ? CreateSceneCommandList(*pFrame) : nullptr;
    if (commands == nullptr || record == nullptr)
    {
        return false;
    }
    if (record(*commands) == false)
    {
        AbortSceneFrame();
        return false;
    }
    return pFrame->FinishRecording();
}

void RenderCommand::AbortSceneFrame()
{
    if (s_pSceneFrame != nullptr)
    {
        s_pSceneFrame->AbortFrame();
    }
}

}
