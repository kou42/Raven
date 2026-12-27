#include "DX12SceneRuntime.h"

#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"

namespace Raven
{

Ref<RHIComputeCommandEncoder> DX12SceneRuntime::CreateComputeCommandEncoder()
{
    return m_Initialized == true ? m_Device->CreateComputeCommandEncoder() : nullptr;
}

bool DX12SceneRuntime::CreateAuxiliaryUIWindow(Window& window)
{
    if (m_Initialized == false || m_Device == nullptr || &window == m_Window ||
        m_AuxiliaryWindows.find(&window) != m_AuxiliaryWindows.end())
    {
        return false;
    }
    auto state = CreateScope<AuxiliaryUIWindow>();
    if (state->Context.Init(window, &m_Context) == false)
    {
        return false;
    }
    state->Width = window.GetFramebufferWidth();
    state->Height = window.GetFramebufferHeight();
    m_AuxiliaryWindows.emplace(&window, std::move(state));
    return true;
}

void DX12SceneRuntime::DestroyAuxiliaryUIWindow(Window& window)
{
    // ContextのShutdownが共有QueueにFenceを投入して待機し、Native Windowより先に
    // BackBuffer/Descriptor/Allocatorを解放します。MainのDeviceやQueueは存続します。
    m_AuxiliaryWindows.erase(&window);
}

RHIFrameResult DX12SceneRuntime::RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList)
{
    const auto found = m_AuxiliaryWindows.find(&window);
    if (m_Initialized == false || found == m_AuxiliaryWindows.end() ||
        m_Context.GetActiveCommandList() != nullptr)
    {
        return RHIFrameResult::FatalError;
    }
    const uint32_t width = window.GetFramebufferWidth();
    const uint32_t height = window.GetFramebufferHeight();
    if (window.GetState() == WindowState::Minimized || width == 0 || height == 0)
    {
        return RHIFrameResult::ResizeRequired; // 最小化は失敗とせず、旧SwapChainを保って次の有効寸法を待ちます。
    }
    AuxiliaryUIWindow& state = *found->second;
    if (state.Width != width || state.Height != height)
    {
        if (state.Context.Resize(width, height) == false)
        {
            return RHIFrameResult::FatalError;
        }
        state.Width = width;
        state.Height = height;
    }
    PreparedExplicitUI prepared;
    // Mainと同一Device上のPSO/Textureを使用します。準備はどのCommandListも記録して
    // いない境界で行い、Mainが書いたViewportを同じQueueの後続CommandでSamplingします。
    if (state.Renderer.Prepare(*m_Device, drawList,
        math::Vec2(static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight())), width, height,
        m_DefaultTexture, m_UIPipeline, prepared) == false ||
        state.Context.BeginFrame() != RHIFrameResult::Success)
    {
        return RHIFrameResult::FatalError;
    }
    DX12SceneCommandList target(state.Context);
    RHIStatisticsCommandList commands(target, RHIDrawScope::AuxiliaryWindow);
    if (state.Renderer.Draw(commands, m_UIPipeline, prepared) == false)
    {
        // Mainと同じく、記録に失敗したFrameはSubmitもPresentもしません。
        // 失敗したWindowはApplicationがClose予約します。
        state.Context.AbortFrame();
        return RHIFrameResult::FatalError;
    }
    if (RHISceneMeshRenderer::FinishActiveFrame(state.Context) != RHIFrameResult::Success)
    {
        return RHIFrameResult::FatalError;
    }
    Renderer::RecordDraws(commands);
    return RHIFrameResult::Success;
}

bool DX12SceneRuntime::SupportsSceneFrameCapture() const
{
    return m_Initialized == true && m_Device != nullptr;
}

Ref<RHIOffscreenRenderTarget>
DX12SceneRuntime::CreateOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (SupportsSceneFrameCapture() == false)
    {
        return nullptr;
    }
    return m_Device->CreateOffscreenRenderTarget(specification);
}

bool DX12SceneRuntime::CaptureMainSceneFrame()
{
    if (SupportsSceneFrameCapture() == false ||
        m_PreparedFrame != nullptr ||
        m_Context.GetActiveCommandList() != nullptr)
    {
        return false;
    }

    auto prepared = CreateScope<Renderer::PreparedRHISceneFrame>();
    if (PrepareCurrentSceneFrame(*prepared) == false)
    {
        return false;
    }
    m_PreparedFrame = std::move(prepared);
    return true;
}

bool DX12SceneRuntime::CaptureOffscreenSceneFrame(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID)
{
    if (SupportsSceneFrameCapture() == false ||
        renderTarget == nullptr || renderTarget->IsValid() == false ||
        m_PreparedFrame == nullptr ||
        m_Context.GetActiveCommandList() != nullptr)
    {
        return false;
    }

    PreparedOffscreenSceneFrame prepared;
    prepared.RenderTarget = renderTarget;
    prepared.SelectedEntityID = selectedEntityID;
    if (PrepareCurrentSceneFrame(prepared.SceneFrame) == false)
    {
        return false;
    }
    m_PreparedOffscreenFrames.push_back(std::move(prepared));
    return true;
}

bool DX12SceneRuntime::PrepareCurrentSceneFrame(
    Renderer::PreparedRHISceneFrame& outFrame)
{
    if (Renderer::PrepareRHISceneFrame(*m_Device, m_OpaquePipeline,
        m_TransparentPipeline, m_DefaultTexture,
        DX12ClipCorrection(), outFrame, m_MaterialPipelines, &m_ScenePipelines) == false ||
        Renderer::PrepareRHIDebugLines(*m_Device, m_DefaultTexture,
            m_DebugLinePipelines, DX12ClipCorrection(),
            outFrame.DebugLineItems) == false)
    {
        return false;
    }
    outFrame.DebugLinePipeline = m_DebugLinePipelines.Overlay;
    outFrame.Effects = Renderer::PrepareRHISceneEffects(*m_Device);
    return true;
}

bool DX12SceneRuntime::DrawPreparedOffscreenSceneFrame(
    RHISceneCommandList& commands,
    const PreparedOffscreenSceneFrame& prepared)
{
    const std::array<float, 4>& clearColor =
        prepared.RenderTarget->GetSpecification().ClearColor;
    if (Renderer::RecordRHISceneEffectPasses(commands, prepared.SceneFrame.Effects) == false ||
        commands.BeginOffscreenRenderTarget(
        prepared.RenderTarget, clearColor.data()) == false)
    {
        return false;
    }

    // 途中のDrawが失敗してもEndを試み、SwapChain Passを閉じたまま残しません。
    bool drawn = RHISceneMeshRenderer::Draw(
        commands, prepared.SceneFrame.OpaquePipeline,
        prepared.SceneFrame.TransparentPipeline,
        prepared.SceneFrame.Items);
    // Scene ViewのColor Pass内で通常描画のDepthを共有し、Picking Passには元のItemだけを渡します。
    if (drawn == true)
    {
        drawn = Renderer::DrawRHISelectionOutline(commands, m_OutlinePipeline,
            prepared.SceneFrame.Items, prepared.SelectedEntityID, m_MaterialOutlinePipeline);
    }
    if (drawn == true)
    {
        drawn = Renderer::RecordRHISceneEffectComposites(commands, prepared.SceneFrame.Effects);
    }
    if (drawn == true &&
        prepared.SceneFrame.DebugLineItems.empty() == false)
    {
        drawn = prepared.SceneFrame.DebugLinePipeline != nullptr &&
            RHISceneMeshRenderer::Draw(
                commands, prepared.SceneFrame.DebugLinePipeline,
                prepared.SceneFrame.DebugLinePipeline,
                prepared.SceneFrame.DebugLineItems);
    }

    RHIEntityPickingRequest pickingRequest{};
    if (drawn == true &&
        prepared.RenderTarget->TakePendingEntityPickingRequest(pickingRequest) == true)
    {
        const bool beganPicking = commands.BeginEntityPickingPass(
            prepared.RenderTarget, pickingRequest);
        bool picked = false;
        bool endedPicking = false;
        if (beganPicking == true)
        {
            picked = RHISceneMeshRenderer::DrawEntityPicking(
                commands, m_PickingPipeline, prepared.SceneFrame.Items,
                m_MaterialPickingPipeline);
            // Draw失敗時もAttachmentをCOPY_SOURCEから戻すためEndを必ず試みます。
            endedPicking = commands.EndEntityPickingPass(
                prepared.RenderTarget, pickingRequest);
        }
        drawn = beganPicking == true && picked == true && endedPicking == true;
    }

    const bool ended =
        commands.EndOffscreenRenderTarget(prepared.RenderTarget);
    return drawn == true && ended == true;
}

} // namespace Raven
