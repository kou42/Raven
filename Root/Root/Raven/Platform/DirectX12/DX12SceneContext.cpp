#include "DX12SceneContext.h"
#include "DX12OffscreenRenderTarget.h"
#include "DX12SceneRHIBuffer.h"
#include "DX12SceneRHITexture.h"

#include "Raven/Core/Window.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <GLFW/glfw3.h>

#include <climits>
#include <iostream>

namespace Raven
{
static_assert(DX12SwapChain::BufferCount ==
    DX12OffscreenRenderTarget::PickingReadbackSlotCount);

DX12SceneContext::~DX12SceneContext()
{
    Shutdown();
}

RHIContextIdentity DX12SceneContext::GetIdentity() const
{
    if (m_FatalError == true || m_ContextLifetime == nullptr)
    {
        return {};
    }
    return { m_Shared->Lifetime, m_ContextLifetime };
}

bool DX12SceneContext::Init(Window& window, DX12SceneContext* sharedContext)
{
    Shutdown();
    if (window.GetBackend() != RHIBackend::DirectX12 ||
        window.GetPlatformWindowHandle() == nullptr ||
        window.GetNativeWindow() == nullptr)
    {
        return false;
    }

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(static_cast<GLFWwindow*>(window.GetNativeWindow()), &width, &height);
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    if (sharedContext != nullptr)
    {
        if (sharedContext == this || sharedContext->m_Shared == nullptr ||
            sharedContext->m_FatalError == true ||
            sharedContext->GetActiveCommandList() != nullptr)
        {
            return false;
        }
        m_Shared = sharedContext->m_Shared;
    }
    else
    {
        m_Shared = std::make_shared<SharedDeviceState>();
        if (m_Shared->Factory.Init() == false ||
            m_Shared->Adapters.Enumerate(m_Shared->Factory.GetHandle()) == false)
        {
            Shutdown();
            return false;
        }
        // 列挙順ではDevice生成の可否が決まらないため、既存Clear Demoと同じ選択規則を使います。
        bool deviceCreated = false;
        for (const auto& adapter : m_Shared->Adapters.GetAdapters())
        {
            if (m_Shared->Device.Init(adapter) == true)
            {
                deviceCreated = true;
                break;
            }
        }
        if (deviceCreated == false ||
            m_Shared->Queue.Init(m_Shared->Device.GetHandle()) == false)
        {
            Shutdown();
            return false;
        }
    }
    if (m_SwapChain.Init(m_Shared->Factory.GetHandle(), m_Shared->Queue.GetHandle(),
            m_Shared->Device.GetHandle(), window.GetPlatformWindowHandle(),
            static_cast<uint32_t>(width), static_cast<uint32_t>(height)) == false ||
        m_Fence.Init(m_Shared->Device.GetHandle()) == false ||
        m_FrameRenderer.Init(m_Shared->Device.GetHandle(), m_SwapChain) == false)
    {
        Shutdown();
        return false;
    }

    // BackBufferに対応するAllocatorをFence完了後にのみResetします。
    for (uint32_t index = 0; index < DX12SwapChain::BufferCount; ++index)
    {
        FrameResource frame;
        frame.CommandList = std::make_unique<DX12CommandList>();
        if (frame.CommandList->Init(m_Shared->Device.GetHandle()) == false)
        {
            Shutdown();
            return false;
        }
        m_Frames.push_back(std::move(frame));
    }

    std::uint64_t timestampFrequency = 0u;
    if (GetGraphicsTimestampFrequency(timestampFrequency) == true)
    {
        m_TimestampQueries.Init(GetNativeDevice(), DX12SwapChain::BufferCount, timestampFrequency);
    }
    m_CurrentFrame = 0;
    m_VSync = window.IsVSync();
    m_Shared->Device.DrainDebugMessages();
    m_ContextLifetime = CreateRHILifetimeToken();
    return true;
}

bool DX12SceneContext::QueueComputeWork(const Ref<RHIComputeFrameWork>& work)
{
    if (work == nullptr || m_PendingComputeWork != nullptr || m_FrameActive ||
        GetIdentity().IsLive() == false)
    {
        return false;
    }
    m_PendingComputeWork = work;
    return true;
}

ID3D12GraphicsCommandList* DX12SceneContext::GetComputeCommandList() const
{
    return m_RecordingCompute ? GetActiveCommandList() : nullptr;
}

bool DX12SceneContext::CanDrawComputeIndirect(const RHIComputeFrameWork* pWork) const
{
    return m_FrameActive && m_RecordingCompute == false && m_GraphicsPipelineBound &&
        (pWork == nullptr || (m_CurrentFrame < m_Frames.size() && m_Frames[m_CurrentFrame].ComputeWork.get() == pWork));
}

bool DX12SceneContext::GetGraphicsTimestampFrequency(std::uint64_t& frequency) const
{
    return m_Shared != nullptr && m_Shared->Queue.IsValid() &&
        SUCCEEDED(m_Shared->Queue.GetHandle()->GetTimestampFrequency(&frequency)) && frequency != 0;
}

RHIFrameResult DX12SceneContext::BeginFrame()
{
    if (m_FatalError == true || m_FrameActive == true || m_CurrentFrame >= m_Frames.size() ||
        m_Frames[m_CurrentFrame].CommandList == nullptr)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    FrameResource& frame = m_Frames[m_CurrentFrame];
    if (m_FrameRenderer.BeginFrame(m_SwapChain, *frame.CommandList,
        m_Fence, frame.FenceValue) == false)
    {
        m_Shared->Device.DrainDebugMessages();
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    // BeginFrameのFence待機後は前回このFrameが参照したBufferを解放できます。
    // GPUがまだ読むBufferをEntity側のRef破棄だけで解放しないための保持です。
    for (const PendingEntityPickingReadback& readback :
        frame.PendingPickingReadbacks)
    {
        if (readback.Target != nullptr)
        {
            // 新しいClickでSequenceが更新済みの場合、Target側が古い結果を安全に破棄します。
            readback.Target->ResolveEntityPickingReadback(
                readback.Slot, readback.Sequence);
        }
    }
    frame.PendingPickingReadbacks.clear();
    m_TimestampQueries.Resolve(m_CurrentFrame);
    frame.RetainedBuffers.clear();
    frame.RetainedPipelines.clear();
    frame.RetainedTextures.clear();
    frame.RetainedDescriptorHeaps.clear();
    frame.RetainedRenderTargets.clear();
    if (frame.ComputeWork != nullptr)
    {
        frame.ComputeWork->Complete(frame.ComputeSubmitted);
        frame.ComputeWork.reset();
        frame.ComputeSubmitted = false;
    }

    // BeginFrame以降の失敗では記録中のCommandListが残るため、同Contextを再利用しません。
    m_FrameActive = true;
    m_FrameSubmitted = false;
    m_GraphicsPipelineBound = false;
    frame.ComputeWork = std::move(m_PendingComputeWork);
    if (frame.ComputeWork != nullptr)
    {
        // Graphics側の初期化前にComputeを記録し、同じSubmitで依存を維持します。
        m_RecordingCompute = true;
        const bool recorded = frame.ComputeWork->Record();
        m_RecordingCompute = false;
        if (recorded == false)
        {
            m_FatalError = true;
            return RHIFrameResult::FatalError;
        }
    }
    if (m_FrameRenderer.BeginRenderTarget(m_SwapChain, *frame.CommandList) == false ||
        m_FrameRenderer.ClearRenderTarget(*frame.CommandList, m_ClearColor) == false)
    {
        m_Shared->Device.DrainDebugMessages();
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    // CommandList Reset後はRasterizer stateを毎Frame記録します。
    const auto& backBuffers = m_SwapChain.GetBackBuffers();
    const UINT backBufferIndex = m_SwapChain.GetCurrentBackBufferIndex();
    if (backBufferIndex >= backBuffers.size() || backBuffers[backBufferIndex] == nullptr)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    const D3D12_RESOURCE_DESC description = backBuffers[backBufferIndex]->GetDesc();
    if (SetViewport(0, 0, static_cast<uint32_t>(description.Width), description.Height) == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    return RHIFrameResult::Success;
}

void DX12SceneContext::AbortFrame()
{
    if (m_FrameActive == true && m_FrameSubmitted == false)
    {
        // 記録中のnative命令はSubmitせず、既存Shutdownに破棄を任せます。
        m_FatalError = true;
    }
}

RHIFrameResult DX12SceneContext::EndFrame()
{
    if (m_FatalError == true || m_FrameActive == false || m_FrameSubmitted == true ||
        m_CurrentFrame >= m_Frames.size() ||
        m_ActiveOffscreenRenderTarget != nullptr || m_OffscreenSequenceActive == true)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    DX12CommandList& commandList = *m_Frames[m_CurrentFrame].CommandList;
    if (m_FrameRenderer.EndRenderTarget(m_SwapChain, commandList) == false ||
        m_FrameRenderer.EndFrame(m_Shared->Queue, commandList) == false)
    {
        m_Shared->Device.DrainDebugMessages();
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    m_FrameSubmitted = true;
    m_Frames[m_CurrentFrame].ComputeSubmitted = true;
    return RHIFrameResult::Success;
}

RHIFrameResult DX12SceneContext::Present()
{
    if (m_FatalError == true || m_FrameActive == false || m_FrameSubmitted == false ||
        m_CurrentFrame >= m_Frames.size())
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    FrameResource& frame = m_Frames[m_CurrentFrame];
    const bool presented = m_FrameRenderer.Present(
        m_SwapChain, m_Shared->Queue, m_Fence, frame.FenceValue, m_VSync);
    m_Shared->Device.DrainDebugMessages();
    if (presented == false)
    {
        // Execute後のPresent/Signal失敗はFatalとして扱い、Contextを再生成します。
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    m_FrameActive = false;
    m_FrameSubmitted = false;
    m_GraphicsPipelineBound = false;
    m_CurrentFrame = (m_CurrentFrame + 1) % static_cast<uint32_t>(m_Frames.size());
    return RHIFrameResult::Success;
}

bool DX12SceneContext::Resize(uint32_t width, uint32_t height)
{
    if (m_FatalError == true || width == 0 || height == 0 || m_FrameActive == true ||
        m_SwapChain.IsValid() == false || m_Shared->Queue.IsValid() == false)
    {
        return false;
    }

    // ResizeBuffers前に旧BackBufferを参照するGPU Commandをすべて完了させます。
    if (m_Fence.SignalAndWait(m_Shared->Queue.GetHandle()) == false ||
        m_SwapChain.Resize(width, height) == false ||
        m_FrameRenderer.RebuildRenderTargets(m_Shared->Device.GetHandle(), m_SwapChain) == false)
    {
        m_Shared->Device.DrainDebugMessages();
        // Fence待機またはSwapChain/RTVの部分再生成失敗後は再利用しません。
        m_FatalError = true;
        return false;
    }
    m_CurrentFrame = 0;
    for (auto& frame : m_Frames)
    {
        if (frame.ComputeWork != nullptr)
        {
            frame.ComputeWork->Complete(frame.ComputeSubmitted);
            frame.ComputeWork.reset();
            frame.ComputeSubmitted = false;
        }
    }
    m_Shared->Device.DrainDebugMessages();
    return true;
}

bool DX12SceneContext::SetViewport(
    uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || width == 0 || height == 0 ||
        static_cast<uint64_t>(x) + width > static_cast<uint64_t>(LONG_MAX) ||
        static_cast<uint64_t>(y) + height > static_cast<uint64_t>(LONG_MAX))
    {
        return false;
    }

    // DX12のViewport/ScissorはDraw時のCommandList stateとして記録します。
    D3D12_VIEWPORT viewport{};
    viewport.TopLeftX = static_cast<float>(x);
    viewport.TopLeftY = static_cast<float>(y);
    viewport.Width = static_cast<float>(width);
    viewport.Height = static_cast<float>(height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    D3D12_RECT scissor{};
    scissor.left = static_cast<LONG>(x);
    scissor.top = static_cast<LONG>(y);
    scissor.right = static_cast<LONG>(x + width);
    scissor.bottom = static_cast<LONG>(y + height);
    commandList->RSSetViewports(1, &viewport);
    commandList->RSSetScissorRects(1, &scissor);
    return true;
}

RHIScenePixelRect DX12SceneContext::GetActiveRenderRect() const
{
    if (m_ActiveOffscreenRenderTarget != nullptr)
    {
        const auto& specification = m_ActiveOffscreenRenderTarget->GetSpecification();
        return {0, 0, specification.Width, specification.Height};
    }
    const auto& buffers = m_SwapChain.GetBackBuffers();
    const auto frame = m_SwapChain.GetCurrentBackBufferIndex();
    if (frame >= buffers.size() || buffers[frame] == nullptr)
    {
        return {};
    }
    const auto description = buffers[frame]->GetDesc();
    return {0, 0, static_cast<uint32_t>(description.Width), description.Height};
}

bool DX12SceneContext::SetScissor(
    int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    const auto target = GetActiveRenderRect();
    if (commandList == nullptr || IsSceneViewportInBounds(target, target.Width, target.Height) == false)
    {
        return false;
    }
    const auto clipped = ClipSceneScissor({x, y, width, height}, target.Width, target.Height);
    const D3D12_RECT scissor{clipped.X, clipped.Y,
        clipped.X + static_cast<LONG>(clipped.Width), clipped.Y + static_cast<LONG>(clipped.Height)};
    commandList->RSSetScissorRects(1, &scissor);
    return true;
}

bool DX12SceneContext::DisableScissor()
{
    const auto target = GetActiveRenderRect();
    return SetScissor(0, 0, target.Width, target.Height);
}

bool DX12SceneContext::ClearColorAttachment(const float color[4])
{
    if (color == nullptr || GetActiveCommandList() == nullptr ||
        m_CurrentFrame >= m_Frames.size() ||
        m_Frames[m_CurrentFrame].CommandList == nullptr)
    {
        return false;
    }

    if (m_ActiveOffscreenRenderTarget != nullptr)
    {
        // Picking中は整数AttachmentがBindされているため、Color用のClearを受け付けません。
        const auto native =
            std::dynamic_pointer_cast<DX12OffscreenRenderTarget>(m_ActiveOffscreenRenderTarget);
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv =
            native != nullptr ? native->GetRTV() : D3D12_CPU_DESCRIPTOR_HANDLE{};
        if (m_EntityPickingPassActive == true || rtv.ptr == 0)
        {
            return false;
        }
        GetActiveCommandList()->ClearRenderTargetView(rtv, color, 0, nullptr);
        return true;
    }

    // BeginFrameのClear色設定とは異なり、現在のCommandListに即時記録します。
    // FrameRenderer側でRenderTargetActiveかどうかも検証します。
    return m_FrameRenderer.ClearRenderTarget(
        *m_Frames[m_CurrentFrame].CommandList, color);
}

void DX12SceneContext::SetClearColor(const float color[4])
{
    if (color == nullptr)
    {
        return;
    }
    for (uint32_t component = 0; component < 4; ++component)
    {
        m_ClearColor[component] = color[component];
    }
}

ID3D12GraphicsCommandList* DX12SceneContext::GetActiveCommandList() const
{
    if (m_FatalError == true || m_FrameActive == false || m_FrameSubmitted == true ||
        m_CurrentFrame >= m_Frames.size() ||
        m_Frames[m_CurrentFrame].CommandList == nullptr)
    {
        return nullptr;
    }
    return m_Frames[m_CurrentFrame].CommandList->GetHandle();
}

ID3D12Device* DX12SceneContext::GetNativeDevice() const
{
    return m_Shared != nullptr ? m_Shared->Device.GetHandle() : nullptr;
}

bool DX12SceneContext::RetainDrawBuffers(
    const Ref<RHIBuffer>& vertexBuffer, const Ref<RHIBuffer>& indexBuffer)
{
    if (GetActiveCommandList() == nullptr ||
        vertexBuffer == nullptr || indexBuffer == nullptr)
    {
        return false;
    }
    FrameResource& frame = m_Frames[m_CurrentFrame];
    frame.RetainedBuffers.push_back(vertexBuffer);
    frame.RetainedBuffers.push_back(indexBuffer);
    return true;
}

bool DX12SceneContext::BindGraphicsPipeline(
    ID3D12PipelineState* pipelineState, ID3D12RootSignature* rootSignature)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || pipelineState == nullptr || rootSignature == nullptr ||
        (m_FrameRenderer.IsRenderTargetActive() == false && m_ActiveOffscreenRenderTarget == nullptr))
    {
        return false;
    }

    // CommandListのResetでPSO/Root Signatureは引き継がれません。
    // 毎Frame明示的にBindしてからIndexed Drawを許可します。
    commandList->SetGraphicsRootSignature(rootSignature);
    commandList->SetPipelineState(pipelineState);
    m_GraphicsPipelineBound = true;
    return true;
}

bool DX12SceneContext::RetainGraphicsPipeline(
    const Ref<RHIGraphicsPipeline>& pipeline)
{
    if (GetActiveCommandList() == nullptr || pipeline == nullptr ||
        m_GraphicsPipelineBound == false)
    {
        return false;
    }
    // PSO/Root Signatureも記録済みGPU命令が参照するためFence完了まで保持します。
    m_Frames[m_CurrentFrame].RetainedPipelines.push_back(pipeline);
    return true;
}

bool DX12SceneContext::IsGraphicsPipelineBound() const
{
    return GetActiveCommandList() != nullptr && m_GraphicsPipelineBound == true;
}

bool DX12SceneContext::SetClipTransform(
    const std::array<float, 16>& transform)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false)
    {
        return false;
    }
    // Root Signatureのb0へcolumn-major行列を16 DWORDで記録します。
    commandList->SetGraphicsRoot32BitConstants(
        0, static_cast<UINT>(transform.size()), transform.data(), 0);
    return true;
}

bool DX12SceneContext::SetMaterialTint(
    const std::array<float, 4>& tint)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false)
    {
        return false;
    }
    // Root Signatureのb1へRGBAを4 DWORDで記録します。
    commandList->SetGraphicsRoot32BitConstants(
        1, static_cast<UINT>(tint.size()), tint.data(), 0);
    return true;
}

bool DX12SceneContext::SetMaterialConstants(const float* pValues, uint32_t count, uint32_t offset)
{
    constexpr uint32_t capacity = sizeof(RHISceneMaterialConstants) / sizeof(float);
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false || pValues == nullptr ||
        count == 0u || offset > capacity || count > capacity - offset)
    {
        return false;
    }
    // 呼び出し側は、b3を持つSceneMaterialConstants契約のPipelineをBind済みです。
    commandList->SetGraphicsRoot32BitConstants(4, count, pValues, offset);
    return true;
}

bool DX12SceneContext::SetEntityID(std::int32_t entityID)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false || entityID <= 0)
    {
        return false;
    }
    // Root Signatureのb2へ符号付きR32 EntityIndexを1 DWORDで記録します。
    commandList->SetGraphicsRoot32BitConstants(3, 1u, &entityID, 0u);
    return true;
}

Ref<DX12SceneRHITexture> DX12SceneContext::ResolveBindableTexture(const Ref<RHITexture>& texture) const
{
    auto native = std::dynamic_pointer_cast<DX12SceneRHITexture>(texture);
    if (native == nullptr || native->IsCompatibleWith(GetIdentity()) == false ||
        native->GetOwnerDevice() != GetNativeDevice() ||
        native->GetNativeTexture() == nullptr || native->GetSrvHeap() == nullptr ||
        // 書き込み中のColor Attachmentは、End後にPIXEL_SHADER_RESOURCEへ戻るまで参照できません。
        (m_ActiveOffscreenRenderTarget != nullptr &&
            m_ActiveOffscreenRenderTarget->GetColorAttachment() == texture))
    {
        return nullptr;
    }
    return native;
}

bool DX12SceneContext::BindTexture(const Ref<RHITexture>& texture)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    const auto native = ResolveBindableTexture(texture);
    if (commandList == nullptr || m_GraphicsPipelineBound == false || native == nullptr)
    {
        return false;
    }

    // Shader-visible Heapは同時に1つだけBindできます。
    // 描画ごとにTexture固有Heapへ切り替え、t0のDescriptor Tableを再設定します。
    ID3D12DescriptorHeap* heaps[] = { native->GetSrvHeap() };
    commandList->SetDescriptorHeaps(1, heaps);
    commandList->SetGraphicsRootDescriptorTable(2, native->GetSrvGpuHandle());
    // Texture本体とDescriptor HeapをGPUのFence完了まで保持します。
    m_Frames[m_CurrentFrame].RetainedTextures.push_back(texture);
    return true;
}

bool DX12SceneContext::BindScreenPass(const Ref<RHITexture>& first,
    const Ref<RHITexture>& second, const RHIScreenPassConstants& constants)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false ||
        (first == nullptr && second != nullptr))
    {
        return false;
    }

    FrameResource& frame = m_Frames[m_CurrentFrame];
    if (first != nullptr)
    {
        const auto nativeFirst = ResolveBindableTexture(first);
        const auto nativeSecond = ResolveBindableTexture(second);
        if (nativeFirst == nullptr || (second != nullptr && nativeSecond == nullptr))
        {
            return false;
        }
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap = nativeFirst->GetSrvHeap();
        if (second != nullptr)
        {
            heap = nativeFirst->GetSrvPairHeap(nativeSecond);
        }
        if (heap == nullptr)
        {
            return false;
        }
        ID3D12DescriptorHeap* heaps[] = { heap.Get() };
        commandList->SetDescriptorHeaps(1, heaps);
        D3D12_GPU_DESCRIPTOR_HANDLE handle = heap->GetGPUDescriptorHandleForHeapStart();
        commandList->SetGraphicsRootDescriptorTable(1, handle);
        frame.RetainedTextures.push_back(first);
        if (second != nullptr)
        {
            handle.ptr += GetNativeDevice()->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            commandList->SetGraphicsRootDescriptorTable(2, handle);
            frame.RetainedTextures.push_back(second);
        }
        // 組のHeapは次の生成で差し替わるため、Textureとは別にFence完了まで保持します。
        frame.RetainedDescriptorHeaps.push_back(std::move(heap));
    }
    commandList->SetGraphicsRoot32BitConstants(
        0, static_cast<UINT>(constants.size()), constants.data(), 0);
    return true;
}

bool DX12SceneContext::Draw(uint32_t vertexCount, PrimitiveTopology topology)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false ||
        IsSceneVertexCountValid(vertexCount, topology) == false)
    {
        return false;
    }
    commandList->IASetPrimitiveTopology(topology == PrimitiveTopology::Lines ?
        D3D_PRIMITIVE_TOPOLOGY_LINELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commandList->DrawInstanced(vertexCount, 1, 0, 0);
    return true;
}

bool DX12SceneContext::MatchesActiveTarget(const RHIGraphicsPipelineSpecification& specification) const
{
    const RHITextureFormat target = m_ActiveOffscreenRenderTarget != nullptr ?
        m_ActiveOffscreenRenderTarget->GetSpecification().ColorFormat : RHITextureFormat::RGBA8;
    if (IsRHIFloatTextureFormat(target) == false)
    {
        return IsRHIFloatColorFormat(specification.ColorFormat) == false;
    }
    return specification.ColorFormat ==
            (target == RHITextureFormat::R16F ? RHIColorFormat::R16Float : RHIColorFormat::R32Float) &&
        (specification.DepthFormat != RHIDepthFormat::None) ==
            m_ActiveOffscreenRenderTarget->GetSpecification().EnableDepth;
}

bool DX12SceneContext::BeginOffscreenSequence()
{
    if (GetActiveCommandList() == nullptr || m_OffscreenSequenceActive == true ||
        m_ActiveOffscreenRenderTarget != nullptr ||
        m_FrameRenderer.EndRenderTarget(m_SwapChain, *m_Frames[m_CurrentFrame].CommandList) == false)
    {
        return false;
    }
    m_GraphicsPipelineBound = false;
    m_OffscreenSequenceActive = true;
    return true;
}

bool DX12SceneContext::EndOffscreenSequence()
{
    if (GetActiveCommandList() == nullptr || m_OffscreenSequenceActive == false ||
        m_ActiveOffscreenRenderTarget != nullptr)
    {
        return false;
    }
    m_OffscreenSequenceActive = false;
    m_GraphicsPipelineBound = false;
    return ResumeSwapChainPass();
}

bool DX12SceneContext::MeasureGpuTime(
    const std::function<bool()>& work, Ref<RHIComputeTimestamp>& timestamp)
{
    timestamp.reset();
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || work == nullptr)
    {
        return false;
    }
    std::uint32_t interval = 0u;
    const auto result = m_TimestampQueries.Begin(commandList, m_CurrentFrame, interval);
    const bool success = work();
    if (result != nullptr)
    {
        m_TimestampQueries.End(commandList, m_CurrentFrame, interval);
    }
    if (success == true)
    {
        timestamp = result;
    }
    return success;
}

bool DX12SceneContext::BeginOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget,
    const float clearColor[4])
{
    auto native = std::dynamic_pointer_cast<DX12OffscreenRenderTarget>(renderTarget);
    ID3D12GraphicsCommandList* commands = GetActiveCommandList();
    if (commands == nullptr || clearColor == nullptr || native == nullptr ||
        native->IsValid() == false || native->IsCompatibleWith(GetIdentity()) == false ||
        native->GetOwnerDevice() != GetNativeDevice() ||
        m_ActiveOffscreenRenderTarget != nullptr ||
        m_CurrentFrame >= m_Frames.size())
    {
        return false;
    }

    // BeginFrame直後から開いているSwapChain Passを先に閉じます。
    // 同じCommandList上で順序を保つため、Queue SubmitやCPU待機は挟みません。
    DX12CommandList& commandList = *m_Frames[m_CurrentFrame].CommandList;
    // BeginOffscreenSequence()の内側では既に閉じています。
    if (m_OffscreenSequenceActive == false &&
        m_FrameRenderer.EndRenderTarget(m_SwapChain, commandList) == false)
    {
        return false;
    }

    ID3D12Resource* color = native->GetColorResource();
    if (color == nullptr)
    {
        return false;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = color;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    commands->ResourceBarrier(1, &barrier);

    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = native->GetRTV();
    if (rtv.ptr == 0)
    {
        return false;
    }
    if (native->GetSpecification().EnableDepth == true)
    {
        const D3D12_CPU_DESCRIPTOR_HANDLE dsv = native->GetDSV();
        if (dsv.ptr == 0)
        {
            return false;
        }
        commands->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        commands->ClearDepthStencilView(
            dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    }
    else
    {
        commands->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    }
    commands->ClearRenderTargetView(rtv, clearColor, 0, nullptr);

    const RHIOffscreenRenderTargetSpecification& specification =
        native->GetSpecification();
    if (SetViewport(0u, 0u, specification.Width, specification.Height) == false)
    {
        return false;
    }
    m_GraphicsPipelineBound = false;
    m_ActiveOffscreenRenderTarget = renderTarget;
    return true;
}

bool DX12SceneContext::EndOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    auto native = std::dynamic_pointer_cast<DX12OffscreenRenderTarget>(renderTarget);
    ID3D12GraphicsCommandList* commands = GetActiveCommandList();
    if (commands == nullptr || native == nullptr ||
        m_ActiveOffscreenRenderTarget != renderTarget || m_EntityPickingPassActive ||
        m_CurrentFrame >= m_Frames.size())
    {
        return false;
    }

    ID3D12Resource* color = native->GetColorResource();
    if (color == nullptr)
    {
        return false;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = color;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    commands->ResourceBarrier(1, &barrier);

    // Descriptor HeapとAttachmentを含むTarget全体をFence完了まで保持します。
    m_Frames[m_CurrentFrame].RetainedRenderTargets.push_back(renderTarget);
    m_ActiveOffscreenRenderTarget.reset();
    m_GraphicsPipelineBound = false;
    return m_OffscreenSequenceActive == true || ResumeSwapChainPass() == true;
}

bool DX12SceneContext::ResumeSwapChainPass()
{
    DX12CommandList& commandList = *m_Frames[m_CurrentFrame].CommandList;
    if (m_FrameRenderer.BeginRenderTarget(m_SwapChain, commandList) == false)
    {
        return false;
    }
    const auto& backBuffers = m_SwapChain.GetBackBuffers();
    const UINT backBufferIndex = m_SwapChain.GetCurrentBackBufferIndex();
    if (backBufferIndex >= backBuffers.size() || backBuffers[backBufferIndex] == nullptr)
    {
        return false;
    }
    const D3D12_RESOURCE_DESC description = backBuffers[backBufferIndex]->GetDesc();
    return SetViewport(
        0u, 0u, static_cast<uint32_t>(description.Width), description.Height);
}

bool DX12SceneContext::BeginEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget,
    const RHIEntityPickingRequest& request)
{
    auto native = std::dynamic_pointer_cast<DX12OffscreenRenderTarget>(renderTarget);
    ID3D12GraphicsCommandList* commands = GetActiveCommandList();
    if (commands == nullptr || native == nullptr ||
        native->SupportsEntityPicking() == false || m_EntityPickingPassActive ||
        m_ActiveOffscreenRenderTarget != renderTarget ||
        request.Sequence == 0u ||
        request.X >= native->GetSpecification().Width ||
        request.Y >= native->GetSpecification().Height)
    {
        return false;
    }

    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = native->GetPickingRTV();
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv = native->GetDSV();
    if (rtv.ptr == 0u || dsv.ptr == 0u)
    {
        return false;
    }
    commands->OMSetRenderTargets(1u, &rtv, FALSE, &dsv);
    constexpr float clearEntity[4] = { -1.0f, 0.0f, 0.0f, 0.0f };
    commands->ClearRenderTargetView(rtv, clearEntity, 0u, nullptr);
    m_GraphicsPipelineBound = false;
    m_EntityPickingPassActive = true;
    return true;
}

bool DX12SceneContext::EndEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget,
    const RHIEntityPickingRequest& request)
{
    auto native = std::dynamic_pointer_cast<DX12OffscreenRenderTarget>(renderTarget);
    ID3D12GraphicsCommandList* commands = GetActiveCommandList();
    if (commands == nullptr || native == nullptr ||
        m_ActiveOffscreenRenderTarget != renderTarget || m_EntityPickingPassActive == false ||
        request.Sequence == 0u || request.X >= native->GetSpecification().Width ||
        request.Y >= native->GetSpecification().Height ||
        m_CurrentFrame >= m_Frames.size() ||
        m_CurrentFrame >= DX12OffscreenRenderTarget::PickingReadbackSlotCount)
    {
        return false;
    }
    ID3D12Resource* picking = native->GetPickingResource();
    ID3D12Resource* readback = native->GetPickingReadback(m_CurrentFrame);
    if (picking == nullptr || readback == nullptr)
    {
        return false;
    }

    D3D12_RESOURCE_BARRIER toCopy{};
    toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toCopy.Transition.pResource = picking;
    toCopy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    toCopy.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    toCopy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    commands->ResourceBarrier(1u, &toCopy);

    D3D12_TEXTURE_COPY_LOCATION destination{};
    destination.pResource = readback;
    destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32_SINT;
    destination.PlacedFootprint.Footprint.Width = 1u;
    destination.PlacedFootprint.Footprint.Height = 1u;
    destination.PlacedFootprint.Footprint.Depth = 1u;
    destination.PlacedFootprint.Footprint.RowPitch =
        D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = picking;
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    source.SubresourceIndex = 0u;
    const D3D12_BOX sourceBox{
        request.X, request.Y, 0u,
        request.X + 1u, request.Y + 1u, 1u
    };
    commands->CopyTextureRegion(
        &destination, 0u, 0u, 0u, &source, &sourceBox);

    D3D12_RESOURCE_BARRIER toRenderTarget = toCopy;
    toRenderTarget.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    toRenderTarget.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    commands->ResourceBarrier(1u, &toRenderTarget);

    const auto rtv = native->GetRTV();
    const auto dsv = native->GetDSV();
    commands->OMSetRenderTargets(1u, &rtv, FALSE, &dsv);
    m_EntityPickingPassActive = false;

    FrameResource& frame = m_Frames[m_CurrentFrame];
    frame.PendingPickingReadbacks.push_back(
        { native, request.Sequence, m_CurrentFrame });
    frame.RetainedRenderTargets.push_back(renderTarget);
    m_GraphicsPipelineBound = false;
    return true;
}

bool DX12SceneContext::DrawIndexed(
    const Ref<RHIBuffer>& vertexBuffer,
    const Ref<RHIBuffer>& indexBuffer,
    uint32_t stride, uint32_t indexCount, uint32_t firstIndex,
    PrimitiveTopology topology)
{
    ID3D12GraphicsCommandList* commandList = GetActiveCommandList();
    if (commandList == nullptr || m_GraphicsPipelineBound == false ||
        vertexBuffer == nullptr || indexBuffer == nullptr || stride == 0 ||
        vertexBuffer->GetSpecification().Usage != RHIBufferUsage::Vertex ||
        indexBuffer->GetSpecification().Usage != RHIBufferUsage::Index)
    {
        return false;
    }

    // 別BackendのRHIBufferや別種Resourceをnative APIへ渡さないようにします。
    auto vertex = std::dynamic_pointer_cast<DX12SceneRHIBuffer>(vertexBuffer);
    auto index = std::dynamic_pointer_cast<DX12SceneRHIBuffer>(indexBuffer);
    if (vertex == nullptr || index == nullptr ||
        vertex->IsCompatibleWith(GetIdentity()) == false ||
        index->IsCompatibleWith(GetIdentity()) == false ||
        vertex->GetSceneBuffer().IsValid() == false ||
        index->GetSceneBuffer().IsValid() == false ||
        vertex->GetSceneBuffer().IsIndexBuffer() == true ||
        index->GetSceneBuffer().IsIndexBuffer() == false ||
        vertex->GetOwnerDevice() != GetNativeDevice() ||
        index->GetOwnerDevice() != GetNativeDevice())
    {
        return false;
    }

    const D3D12_VERTEX_BUFFER_VIEW& originalVertexView =
        vertex->GetSceneBuffer().GetVertexView();
    const D3D12_INDEX_BUFFER_VIEW& indexView =
        index->GetSceneBuffer().GetIndexView();
    const auto availableIndices = std::min<std::size_t>(
        index->GetSceneBuffer().GetIndexCount(), indexView.SizeInBytes / sizeof(uint32_t));
    if (IsSceneIndexRangeValid(availableIndices, firstIndex, indexCount, topology) == false ||
        originalVertexView.SizeInBytes < stride ||
        originalVertexView.SizeInBytes % stride != 0)
    {
        return false;
    }

    // IASetVertexBuffersはViewの値を記録するため、Pipeline指定のstrideを反映した
    // ローカルViewを使用します。Buffer生成時のbyte単位strideは描画に流用しません。
    D3D12_VERTEX_BUFFER_VIEW vertexView = originalVertexView;
    vertexView.StrideInBytes = stride;

    // GPUが描画命令を消費するまで両Bufferを保持してから記録します。
    if (RetainDrawBuffers(vertexBuffer, indexBuffer) == false)
    {
        return false;
    }
    const D3D12_PRIMITIVE_TOPOLOGY nativeTopology = topology == PrimitiveTopology::Lines ?
        D3D_PRIMITIVE_TOPOLOGY_LINELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    commandList->IASetPrimitiveTopology(nativeTopology);
    commandList->IASetVertexBuffers(0, 1, &vertexView);
    commandList->IASetIndexBuffer(&indexView);
    commandList->DrawIndexedInstanced(indexCount, 1, firstIndex, 0, 0);
    return true;
}

void DX12SceneContext::Shutdown()
{
    // 終了通知からの再入でも、このContextへ新規Resourceを発行しません。
    m_ContextLifetime.reset();
    bool gpuCompleted = false;
    if (m_Shared != nullptr && m_Fence.IsValid() == true && m_Shared->Queue.IsValid() == true)
    {
        gpuCompleted = m_Fence.SignalAndWait(m_Shared->Queue.GetHandle());
        if (gpuCompleted == false)
        {
            // Device Removed等ではGPU完了を保証できません。終了処理は継続し、
            // native Resourceの解放失敗をDebug Layerで追跡できるようにします。
            std::cerr << "DX12 Scene Shutdown: GPU Fence wait failed; "
                "resource completion is not guaranteed.\n";
            m_Shared->Device.DrainDebugMessages();
        }
    }
    m_FrameActive = false;
    m_EntityPickingPassActive = false;
    m_OffscreenSequenceActive = false;
    m_FrameSubmitted = false;
    m_FatalError = false;
    m_GraphicsPipelineBound = false;
    m_ActiveOffscreenRenderTarget.reset();
    m_CurrentFrame = 0;
    if (m_PendingComputeWork != nullptr)
    {
        m_PendingComputeWork->Complete(false);
        m_PendingComputeWork.reset();
    }
    for (auto& frame : m_Frames)
    {
        if (frame.ComputeWork != nullptr)
        {
            frame.ComputeWork->Complete(gpuCompleted && frame.ComputeSubmitted);
        }
    }
    m_RecordingCompute = false;
    m_TimestampQueries.Shutdown();
    // Fence待機を試みた後にFrame保持Buffer/PSO/Texture参照を先に解放します。
    // FrameRenderer・SwapChain・Deviceの破棄後まで旧Resourceを保持しません。
    m_Frames.clear();
    m_FrameRenderer.Shutdown();
    m_SwapChain.Shutdown();
    m_Fence.Shutdown();
    m_Shared.reset();
}
} // namespace Raven
