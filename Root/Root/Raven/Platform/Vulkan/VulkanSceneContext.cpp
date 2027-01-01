#include "VulkanSceneContext.h"
#include "VulkanOffscreenRenderTarget.h"
#include "VulkanSceneRHIBuffer.h"
#include "VulkanSceneRHITexture.h"

#include "Raven/Core/Window.h"
#include "Raven/Renderer/RHI/RHIExplicitComputeFrame.h"

#include <GLFW/glfw3.h>

#include <limits>
#include <utility>

namespace Raven
{
namespace
{
RHIFrameResult ToSceneFrameResult(VulkanFrameResult result)
{
    if (result == VulkanFrameResult::Success)
    {
        return RHIFrameResult::Success;
    }
    if (result == VulkanFrameResult::ResizeRequired)
    {
        return RHIFrameResult::ResizeRequired;
    }
    return RHIFrameResult::FatalError;
}
} // namespace

VulkanSceneContext::~VulkanSceneContext()
{
    Shutdown();
}

const VulkanDevice& VulkanSceneContext::GetDevice() const
{
    // 未初期化/Shutdown後も既存のIsValid照会を安全に使えるNeutral Deviceです。
    static const VulkanDevice empty;
    return m_Instance != nullptr ? m_Instance->GetDevice() : empty;
}

RHIContextIdentity VulkanSceneContext::GetIdentity() const
{
    if (m_FatalError == true || m_ContextLifetime == nullptr)
    {
        return {};
    }
    return { m_SharingDomain, m_ContextLifetime };
}

bool VulkanSceneContext::Init(Window& window, VulkanSceneContext* sharedContext, VkFormat preferredSurfaceFormat)
{
    Shutdown();
    if (window.GetBackend() != RHIBackend::Vulkan ||
        window.GetNativeWindow() == nullptr)
    {
        return false;
    }

    int width = 0;
    int height = 0;
    GLFWwindow* nativeWindow = static_cast<GLFWwindow*>(window.GetNativeWindow());
    glfwGetFramebufferSize(nativeWindow, &width, &height);
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    m_VSync = window.IsVSync();
    if (sharedContext != nullptr)
    {
        if (sharedContext == this || sharedContext->m_Instance == nullptr ||
            sharedContext->m_Instance->IsValid() == false || sharedContext->m_FatalError == true ||
            sharedContext->GetActiveCommandBuffer() != VK_NULL_HANDLE)
        {
            return false;
        }
        m_Instance = sharedContext->m_Instance;
        m_SharingDomain = sharedContext->m_SharingDomain;
    }
    else
    {
        m_SharingDomain = CreateRHILifetimeToken();
        m_Instance = CreateRef<VulkanInstance>();
        if (m_Instance->Init() == false)
        {
            Shutdown();
            return false;
        }
    }
    // 倍精度は、VulkanDeviceが有効にしていません。
    m_ComputeDevice = CreateRef<VulkanComputeDevice>(VulkanComputeDevice{m_Instance,
        GetDevice().GetPhysicalDeviceHandle(), GetDevice().GetHandle(), GetDevice().GetGraphicsQueueFamilyIndex(), true, false});
    // SwapChain::Initが、このSurfaceでも共有Graphics QueueがPresent可能か検証します。
    // 非対応Surfaceを別Deviceへ暗黙fallbackせず、Tabの所有権を元Windowに残します。
    if (m_Surface.Init(m_Instance->GetHandle(), nativeWindow) == false ||
        m_SwapChain.Init(GetDevice(), m_Surface.GetHandle(),
            static_cast<uint32_t>(width), static_cast<uint32_t>(height), m_VSync, preferredSurfaceFormat) == false ||
        m_FrameSync.Init(GetDevice(),
            static_cast<uint32_t>(m_SwapChain.GetImages().size())) == false ||
        m_RenderTarget.Init(GetDevice().GetHandle(),
            GetDevice().GetPhysicalDeviceHandle(), m_SwapChain) == false)
    {
        Shutdown();
        return false;
    }

    // Fence完了前のCommandPool再利用を避けるため、Frame Slotごとに確保します。
    for (uint32_t frame = 0; frame < m_FrameSync.GetFrameCount(); ++frame)
    {
        auto commandBuffer = std::make_unique<VulkanCommandBuffer>();
        if (commandBuffer->Init(GetDevice()) == false)
        {
            Shutdown();
            return false;
        }
        m_CommandBuffers.push_back(std::move(commandBuffer));
    }
    m_RecordedBuffers.resize(m_FrameSync.GetFrameCount());
    m_SubmittedBufferFrames.assign(m_FrameSync.GetFrameCount(), false);
    m_RecordedOffscreenRenderTargets.resize(m_FrameSync.GetFrameCount());
    m_RecordedComputeWork.resize(m_FrameSync.GetFrameCount());
    m_ClearColor.float32[3] = 1.0f;
    m_ContextLifetime = CreateRHILifetimeToken();
    return true;
}

bool VulkanSceneContext::QueueComputeWork(const Ref<RHIComputeFrameWork>& work)
{
    if (work == nullptr || m_PendingComputeWork != nullptr || m_FrameActive ||
        GetIdentity().IsLive() == false)
    {
        return false;
    }
    m_PendingComputeWork = work;
    return true;
}

VkCommandBuffer VulkanSceneContext::GetComputeCommandBuffer() const
{
    return m_RecordingCompute ? GetActiveCommandBuffer() : VK_NULL_HANDLE;
}

bool VulkanSceneContext::CanDrawComputeIndirect(const RHIComputeFrameWork* pWork) const
{
    return m_FrameActive && m_RecordingCompute == false && m_BoundGraphicsPipeline != nullptr &&
        (m_SwapChainRenderPassActive || m_ActiveOffscreenRenderTarget != nullptr || m_EntityPickingPassActive) &&
        (pWork == nullptr || (m_ActiveFrame < m_RecordedComputeWork.size() &&
            m_RecordedComputeWork[m_ActiveFrame].get() == pWork));
}

RHIFrameResult VulkanSceneContext::BeginFrame()
{
    if (m_FatalError == true || m_FrameActive == true || (m_Instance == nullptr || m_Instance->IsValid() == false) ||
        m_RenderTarget.IsValid() == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    // 準備済みSnapshotは1回のBeginFrameに対応します。Acquire失敗時は破棄されるため持ち越しません。
    const uint32_t materialDraws = std::exchange(m_PendingMaterialDraws, 0u);
    const uint32_t frame = m_FrameSync.GetCurrentFrameIndex();
    if (frame >= m_CommandBuffers.size() || m_CommandBuffers[frame] == nullptr)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    VulkanCommandBuffer& commandBuffer = *m_CommandBuffers[frame];
    const VulkanFrameResult acquire = m_FrameRenderer.BeginFrame(
        GetDevice(), m_SwapChain, commandBuffer, m_FrameSync);
    if (acquire != VulkanFrameResult::Success)
    {
        if (acquire == VulkanFrameResult::FatalError)
        {
            m_FatalError = true;
        }
        return ToSceneFrameResult(acquire);
    }

    // BeginFrame内部でこのSlotのFence待機が完了しています。
    // 前回SubmitのBufferを解放してから、新しいDrawを記録します。
    if (frame >= m_RecordedBuffers.size() ||
        frame >= m_SubmittedBufferFrames.size() ||
        frame >= m_RecordedOffscreenRenderTargets.size() ||
        frame >= m_RecordedComputeWork.size())
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    m_RecordedBuffers[frame].clear();
    // Fence完了後なので、このSlotのMaterial定数Bufferを再利用・再確保できます。
    if (m_MaterialConstantBuffer.BeginFrame(GetDevice(), frame,
        m_FrameSync.GetFrameCount(), materialDraws) == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    // このslotを使用したSubmitのFence完了後にだけHost Visible Bufferを読みます。
    for (const auto& target : m_RecordedOffscreenRenderTargets[frame])
    {
        const auto native = std::dynamic_pointer_cast<VulkanOffscreenRenderTarget>(target);
        if (native == nullptr || native->ResolveEntityPickingReadback(frame) == false)
        {
            m_FatalError = true;
            return RHIFrameResult::FatalError;
        }
    }
    m_RecordedOffscreenRenderTargets[frame].clear();
    if (m_RecordedComputeWork[frame] != nullptr)
    {
        m_RecordedComputeWork[frame]->Complete(m_SubmittedBufferFrames[frame]);
        m_RecordedComputeWork[frame].reset();
    }
    // 前回SubmitのQuery結果もここで回収します。QueryのResetはRender Passの外で記録します。
    m_TimestampQueries.BeginFrame(GetDevice(), commandBuffer.GetHandle(), frame,
        m_FrameSync.GetFrameCount(), m_SubmittedBufferFrames[frame]);
    m_SubmittedBufferFrames[frame] = false;

    // Acquire成功後に記録が失敗した場合はSemaphoreが未消費になり得ます。
    // FatalError後は同じContextで次Frameを開始せず、Shutdownして再生成します。
    m_FrameActive = true;
    m_ActiveFrame = frame;
    m_RecordedComputeWork[frame] = std::move(m_PendingComputeWork);
    if (m_RecordedComputeWork[frame] != nullptr)
    {
        // DispatchはRender Pass外で記録し、描画と同じCommand Bufferで順序を保ちます。
        m_RecordingCompute = true;
        const bool recorded = m_RecordedComputeWork[frame]->Record();
        m_RecordingCompute = false;
        if (recorded == false)
        {
            m_FatalError = true;
            return RHIFrameResult::FatalError;
        }
    }
    if (m_FrameRenderer.BeginSceneColorTarget(m_SwapChain, commandBuffer) !=
        VulkanFrameResult::Success)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    if (m_RenderTarget.Begin(commandBuffer.GetHandle(),
        m_FrameRenderer.GetAcquiredImageIndex(), m_ClearColor) == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    m_SwapChainRenderPassActive = true;
    m_OffscreenSequenceActive = false;
    m_FrameSubmitted = false;
    m_BoundGraphicsPipeline.reset();
    const VkExtent2D extent = m_SwapChain.GetExtent();
    // Resize直後も初回Draw前に有効なViewport/Scissorを記録します。
    if (SetViewport(0, 0, extent.width, extent.height) == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    return RHIFrameResult::Success;
}

void VulkanSceneContext::AbortFrame()
{
    if (m_FrameActive == true && m_FrameSubmitted == false)
    {
        // 記録中のnative命令はSubmitせず、既存Shutdownに破棄を任せます。
        m_FatalError = true;
    }
}

RHIFrameResult VulkanSceneContext::EndFrame()
{
    if (m_FatalError == true || m_FrameActive == false || m_FrameSubmitted == true ||
        m_ActiveFrame >= m_CommandBuffers.size() ||
        m_ActiveOffscreenRenderTarget != nullptr ||
        m_SwapChainRenderPassActive == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    VulkanCommandBuffer& commandBuffer = *m_CommandBuffers[m_ActiveFrame];
    m_BoundGraphicsPipeline.reset();
    m_RenderTarget.End(commandBuffer.GetHandle());
    m_SwapChainRenderPassActive = false;
    if (m_FrameRenderer.EndSceneColorTarget(m_SwapChain, commandBuffer) !=
        VulkanFrameResult::Success)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }
    const VulkanFrameResult result = m_FrameRenderer.EndFrame(
        GetDevice(), m_SwapChain, commandBuffer, m_FrameSync);
    if (result == VulkanFrameResult::Success)
    {
        m_FrameSubmitted = true;
        // Submit成功時だけFenceを待機対象にします。
        m_SubmittedBufferFrames[m_ActiveFrame] = true;
    }
    if (result == VulkanFrameResult::FatalError)
    {
        m_FatalError = true;
    }
    return ToSceneFrameResult(result);
}

RHIFrameResult VulkanSceneContext::Present()
{
    if (m_FatalError == true || m_FrameActive == false || m_FrameSubmitted == false)
    {
        m_FatalError = true;
        return RHIFrameResult::FatalError;
    }

    const VulkanFrameResult result = m_FrameRenderer.Present(
        GetDevice(), m_SwapChain, m_FrameSync);
    // Present内部でFrame Slotが進むため、ResizeRequiredでも次Frameを開始できます。
    // FatalError後はContextを再利用せずShutdownします。
    m_FrameActive = false;
    m_FrameSubmitted = false;
    if (result == VulkanFrameResult::FatalError)
    {
        m_FatalError = true;
    }
    return ToSceneFrameResult(result);
}

bool VulkanSceneContext::Resize(uint32_t width, uint32_t height)
{
    if (m_FatalError == true || width == 0 || height == 0 || m_FrameActive == true ||
        (m_Instance == nullptr || m_Instance->IsValid() == false))
    {
        return false;
    }

    // Framebuffer/ImageViewは旧SwapChain Imageを参照するため、必ず先に破棄します。
    if (GetDevice().WaitIdle() == false)
    {
        m_FatalError = true;
        return false;
    }
    m_BoundGraphicsPipeline.reset();
    // Descriptor Setは旧Pipeline Layoutに対応するため、Pipeline無効化より先に破棄します。
    DestroyTextureDescriptors();
    // off-screen FramebufferはScene RenderPassを借用するため、RenderPassより先に破棄します。
    for (const auto& weakTarget : m_OffscreenRenderTargets)
    {
        auto target = weakTarget.lock();
        if (target != nullptr)
        {
            target->Shutdown();
        }
    }
    m_OffscreenRenderTargets.clear();
    // Frame Slot数が変わり得るため、GPU完了後に解放して次のBeginFrameで作り直します。
    m_MaterialConstantBuffer.Shutdown();
    m_TimestampQueries.Shutdown();
    m_RecordedOffscreenRenderTargets.clear();
    m_ActiveOffscreenRenderTarget.reset();
    m_RecordedBuffers.clear();
    CompleteComputeWork(true);
    m_SubmittedBufferFrames.clear();
    // RenderPass再生成後に古いPipelineをBindしないようnative handleを無効化します。
    for (const auto& pipeline : m_GraphicsPipelines)
    {
        if (pipeline != nullptr)
        {
            pipeline->Shutdown();
        }
    }
    m_GraphicsPipelineCache.Clear();
    m_GraphicsPipelines.clear();
    m_RenderTarget.Shutdown();
    if (m_SwapChain.Recreate(width, height, m_VSync) == false ||
        m_FrameSync.Init(GetDevice(),
            static_cast<uint32_t>(m_SwapChain.GetImages().size())) == false ||
        m_RenderTarget.Init(GetDevice().GetHandle(),
            GetDevice().GetPhysicalDeviceHandle(), m_SwapChain) == false)
    {
        // SwapChain/FrameSync/RenderTargetの部分再生成失敗後は再利用しません。
        m_FatalError = true;
        return false;
    }
    m_RecordedBuffers.resize(m_FrameSync.GetFrameCount());
    m_SubmittedBufferFrames.assign(m_FrameSync.GetFrameCount(), false);
    m_RecordedOffscreenRenderTargets.resize(m_FrameSync.GetFrameCount());
    m_RecordedComputeWork.resize(m_FrameSync.GetFrameCount());
    return true;
}

bool VulkanSceneContext::SetViewport(
    uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    const VkExtent2D extent = GetActiveRenderExtent();
    if (width == 0 || height == 0 || x >= extent.width || y >= extent.height ||
        width > extent.width - x || height > extent.height - y)
    {
        return false;
    }

    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE)
    {
        return false;
    }

    // VulkanのViewportはFramebuffer左上を原点にし、PipelineのDynamic Stateと対応させます。
    VkViewport viewport{};
    viewport.x = static_cast<float>(x);
    viewport.y = static_cast<float>(y);
    viewport.width = static_cast<float>(width);
    viewport.height = static_cast<float>(height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    VkRect2D scissor{};
    scissor.offset = { static_cast<int32_t>(x), static_cast<int32_t>(y) };
    scissor.extent = { width, height };
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
    return true;
}

bool VulkanSceneContext::SetScissor(
    int32_t x, int32_t y, uint32_t width, uint32_t height)
{
    const VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    const VkExtent2D extent = GetActiveRenderExtent();
    if (commandBuffer == VK_NULL_HANDLE ||
        IsSceneViewportInBounds({0, 0, extent.width, extent.height}, extent.width, extent.height) == false)
    {
        return false;
    }
    const auto clipped = ClipSceneScissor({x, y, width, height}, extent.width, extent.height);
    const VkRect2D scissor{{clipped.X, clipped.Y}, {clipped.Width, clipped.Height}};
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
    return true;
}

bool VulkanSceneContext::DisableScissor()
{
    const auto extent = GetActiveRenderExtent();
    return SetScissor(0, 0, extent.width, extent.height);
}

void VulkanSceneContext::SetClearColor(const float color[4])
{
    if (color == nullptr)
    {
        return;
    }
    for (uint32_t component = 0; component < 4; ++component)
    {
        m_ClearColor.float32[component] = color[component];
    }
}

bool VulkanSceneContext::CopyColorToBuffer(VkBuffer destination, VkDeviceSize destinationSize)
{
    const VkCommandBuffer commands = GetActiveCommandBuffer();
    const VkExtent2D extent = m_SwapChain.GetExtent();
    const VkDeviceSize byteCount = static_cast<VkDeviceSize>(extent.width) * extent.height * 4u;
    const uint32_t imageIndex = m_FrameRenderer.GetAcquiredImageIndex();
    if (commands == VK_NULL_HANDLE || destination == VK_NULL_HANDLE || destinationSize < byteCount ||
        m_SwapChain.SupportsColorReadback() == false || m_SwapChainRenderPassActive == false ||
        m_ActiveOffscreenRenderTarget != nullptr || imageIndex >= m_SwapChain.GetImages().size())
    {
        return false;
    }
    m_RenderTarget.End(commands);
    m_SwapChainRenderPassActive = false;
    VkImageMemoryBarrier imageBarrier{};
    imageBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    imageBarrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    imageBarrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    imageBarrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    imageBarrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    imageBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imageBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    imageBarrier.image = m_SwapChain.GetImages()[imageIndex];
    imageBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    imageBarrier.subresourceRange.levelCount = 1;
    imageBarrier.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &imageBarrier);
    VkBufferImageCopy copy{};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(commands, imageBarrier.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, destination, 1, &copy);
    // Transfer完了だけでなくHostへの可視化も記録します。CPU側は別途Fence/WaitIdleを待ちます。
    VkBufferMemoryBarrier hostBarrier{};
    hostBarrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    hostBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    hostBarrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    hostBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    hostBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    hostBarrier.buffer = destination;
    hostBarrier.size = byteCount;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 0, nullptr, 1, &hostBarrier, 0, nullptr);
    imageBarrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    imageBarrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    imageBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    imageBarrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        0, 0, nullptr, 0, nullptr, 1, &imageBarrier);
    // off-screen復帰と同じLOAD PassでColor/Depthを維持し、通常のEndFrame/Presentへ戻します。
    if (m_RenderTarget.Begin(commands, imageIndex, m_ClearColor, true) == false)
    {
        m_FatalError = true;
        return false;
    }
    m_SwapChainRenderPassActive = true;
    m_BoundGraphicsPipeline.reset();
    return true;
}

bool VulkanSceneContext::ClearColorAttachment(const float color[4])
{
    // vkCmdClearAttachmentsはRenderPass内でのみ有効です。
    // Frame開始時のLoadOp Clearと異なり、Scene描画途中のClearを明示的に記録します。
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    const VkExtent2D extent = GetActiveRenderExtent();
    if (color == nullptr || commandBuffer == VK_NULL_HANDLE || m_EntityPickingPassActive ||
        (m_SwapChainRenderPassActive == false && m_ActiveOffscreenRenderTarget == nullptr) ||
        m_RenderTarget.IsValid() == false || extent.width == 0 || extent.height == 0)
    {
        return false;
    }

    VkClearAttachment attachment{};
    attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    attachment.colorAttachment = 0;
    for (uint32_t component = 0; component < 4; ++component)
    {
        attachment.clearValue.color.float32[component] = color[component];
    }

    // Viewport/ScissorはClear範囲を制限しません。現在の描画先全体を消去します。
    VkClearRect rectangle{};
    rectangle.rect.offset = { 0, 0 };
    rectangle.rect.extent = extent;
    rectangle.baseArrayLayer = 0;
    rectangle.layerCount = 1;
    vkCmdClearAttachments(commandBuffer, 1, &attachment, 1, &rectangle);
    return true;
}

bool VulkanSceneContext::BeginOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget,
    const float clearColor[4])
{
    const auto native =
        std::dynamic_pointer_cast<VulkanOffscreenRenderTarget>(renderTarget);
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || clearColor == nullptr ||
        native == nullptr || native->IsValid() == false ||
        native->IsCompatibleWith(GetIdentity()) == false ||
        native->GetOwnerDevice() != GetDevice().GetHandle() ||
        m_ActiveOffscreenRenderTarget != nullptr ||
        m_SwapChainRenderPassActive == m_OffscreenSequenceActive ||
        m_ActiveFrame >= m_RecordedOffscreenRenderTargets.size())
    {
        return false;
    }

    // SwapChainのRenderPassだけを一時終了します。Present用Layout遷移は行わず、
    // off-screen描画後にLOAD RenderPassで同じColor/Depth内容へ復帰します。
    m_BoundGraphicsPipeline.reset();
    if (m_SwapChainRenderPassActive == true)
    {
        m_RenderTarget.End(commandBuffer);
        m_SwapChainRenderPassActive = false;
    }
    if (native->Begin(commandBuffer, clearColor) == false)
    {
        return false;
    }

    m_ActiveOffscreenRenderTarget = renderTarget;
    const RHIOffscreenRenderTargetSpecification& specification =
        native->GetSpecification();
    return SetViewport(
        0u, 0u, specification.Width, specification.Height);
}

bool VulkanSceneContext::EndOffscreenRenderTarget(
    const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    const auto native =
        std::dynamic_pointer_cast<VulkanOffscreenRenderTarget>(renderTarget);
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || native == nullptr ||
        m_ActiveOffscreenRenderTarget != renderTarget ||
        m_EntityPickingPassActive == true ||
        m_SwapChainRenderPassActive == true ||
        m_ActiveFrame >= m_RecordedOffscreenRenderTargets.size())
    {
        return false;
    }

    m_BoundGraphicsPipeline.reset();
    if (native->End(commandBuffer) == false)
    {
        return false;
    }
    // Framebuffer/Depth/ImageViewをSubmit後のFence完了まで保持します。
    m_RecordedOffscreenRenderTargets[m_ActiveFrame].push_back(renderTarget);
    m_ActiveOffscreenRenderTarget.reset();
    return m_OffscreenSequenceActive == true || ResumeSwapChainPass() == true;
}

bool VulkanSceneContext::BeginOffscreenSequence()
{
    const VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || m_SwapChainRenderPassActive == false ||
        m_OffscreenSequenceActive == true || m_ActiveOffscreenRenderTarget != nullptr)
    {
        return false;
    }
    m_BoundGraphicsPipeline.reset();
    m_RenderTarget.End(commandBuffer);
    m_SwapChainRenderPassActive = false;
    m_OffscreenSequenceActive = true;
    return true;
}

bool VulkanSceneContext::EndOffscreenSequence()
{
    if (GetActiveCommandBuffer() == VK_NULL_HANDLE || m_OffscreenSequenceActive == false ||
        m_ActiveOffscreenRenderTarget != nullptr)
    {
        return false;
    }
    m_OffscreenSequenceActive = false;
    return ResumeSwapChainPass();
}

bool VulkanSceneContext::MeasureGpuTime(
    const std::function<bool()>& work, Ref<RHIComputeTimestamp>& timestamp)
{
    timestamp.reset();
    const VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || work == nullptr)
    {
        return false;
    }
    uint32_t interval = 0u;
    const auto result = m_TimestampQueries.Begin(commandBuffer, m_ActiveFrame, interval);
    const bool success = work();
    if (result != nullptr)
    {
        m_TimestampQueries.End(commandBuffer, m_ActiveFrame, interval);
    }
    if (success == true)
    {
        timestamp = result;
    }
    return success;
}

bool VulkanSceneContext::ResumeSwapChainPass()
{
    if (m_RenderTarget.Begin(GetActiveCommandBuffer(),
        m_FrameRenderer.GetAcquiredImageIndex(), m_ClearColor, true) == false)
    {
        return false;
    }
    m_SwapChainRenderPassActive = true;
    const VkExtent2D extent = m_SwapChain.GetExtent();
    return SetViewport(0u, 0u, extent.width, extent.height);
}

bool VulkanSceneContext::BeginEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    const auto native = std::dynamic_pointer_cast<VulkanOffscreenRenderTarget>(renderTarget);
    const VkCommandBuffer commands = GetActiveCommandBuffer();
    if (commands == VK_NULL_HANDLE || native == nullptr ||
        m_ActiveOffscreenRenderTarget != renderTarget || m_EntityPickingPassActive == true ||
        native->BeginEntityPickingPass(commands, request) == false)
    {
        return false;
    }
    m_BoundGraphicsPipeline.reset();
    m_EntityPickingPassActive = true;
    const auto& specification = native->GetSpecification();
    return SetViewport(0u, 0u, specification.Width, specification.Height);
}

bool VulkanSceneContext::EndEntityPickingPass(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, const RHIEntityPickingRequest& request)
{
    const auto native = std::dynamic_pointer_cast<VulkanOffscreenRenderTarget>(renderTarget);
    const VkCommandBuffer commands = GetActiveCommandBuffer();
    if (commands == VK_NULL_HANDLE || native == nullptr ||
        m_ActiveOffscreenRenderTarget != renderTarget || m_EntityPickingPassActive == false ||
        native->EndEntityPickingPass(commands, m_ActiveFrame, request) == false)
    {
        return false;
    }
    m_BoundGraphicsPipeline.reset();
    m_EntityPickingPassActive = false;
    return true;
}

bool VulkanSceneContext::SetEntityID(std::int32_t entityID)
{
    const VkCommandBuffer commands = GetActiveCommandBuffer();
    if (commands == VK_NULL_HANDLE || m_EntityPickingPassActive == false ||
        m_BoundGraphicsPipeline == nullptr || m_BoundGraphicsPipeline->IsValid() == false ||
        m_BoundGraphicsPipeline->GetSpecification().ColorFormat != RHIColorFormat::R32Sint)
    {
        return false;
    }
    // Picking Fragmentは既存Tint領域の先頭4byteをintとして使います。
    // 全Pipelineで80byteのPush Constant Layoutを共通化し、VertexのMVP領域は維持します。
    vkCmdPushConstants(commands, m_BoundGraphicsPipeline->GetLayout(),
        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
        sizeof(float) * 16u, sizeof(entityID), &entityID);
    return true;
}

VkExtent2D VulkanSceneContext::GetActiveRenderExtent() const
{
    const auto native = std::dynamic_pointer_cast<VulkanOffscreenRenderTarget>(
        m_ActiveOffscreenRenderTarget);
    if (native != nullptr)
    {
        const RHIOffscreenRenderTargetSpecification& specification =
            native->GetSpecification();
        return {specification.Width, specification.Height};
    }
    return m_SwapChain.GetExtent();
}

VkCommandBuffer VulkanSceneContext::GetActiveCommandBuffer() const
{
    if (m_FatalError == true || m_FrameActive == false || m_FrameSubmitted == true ||
        m_ActiveFrame >= m_CommandBuffers.size() ||
        m_CommandBuffers[m_ActiveFrame] == nullptr)
    {
        return VK_NULL_HANDLE;
    }
    return m_CommandBuffers[m_ActiveFrame]->GetHandle();
}

Ref<RHIGraphicsPipeline> VulkanSceneContext::CreateGraphicsPipeline(
    const RHIGraphicsPipelineSpecification& specification)
{
    if (m_FrameActive == true || GetIdentity().IsLive() == false ||
        m_RenderTarget.IsValid() == false ||
        specification.IsValidForBackend(RHIBackend::Vulkan) == false)
    {
        return nullptr;
    }

    const auto identity = GetIdentity();
    if (auto cached = m_GraphicsPipelineCache.Find(identity, specification); cached != nullptr)
    {
        return cached;
    }

    auto pipeline = CreateRef<VulkanGraphicsPipeline>();
    // 色出力はnative SurfaceではなくUNORM ViewのRenderPassと一致させます。
    // SRGB fallback時もここだけnative形式へ戻さず、SceneとUIで同じ出力契約を維持します。
    // Pickingは色表示ではなく整数IDなので、従来どおりR32_SINTの別Pass/形式を使います。
    // R16F/R32Fは途中の値を持つTarget用の別Passで、Depthの有無もRenderPassの互換性に含まれます。
    VkRenderPass renderPass = m_RenderTarget.GetRenderPass();
    VkFormat colorFormat = m_SwapChain.GetColorAttachmentFormat();
    if (specification.ColorFormat == RHIColorFormat::R32Sint)
    {
        renderPass = m_RenderTarget.GetPickingRenderPass();
        colorFormat = VK_FORMAT_R32_SINT;
    }
    else if (IsRHIFloatColorFormat(specification.ColorFormat) == true)
    {
        colorFormat = specification.ColorFormat == RHIColorFormat::R16Float ?
            VK_FORMAT_R16_SFLOAT : VK_FORMAT_R32_SFLOAT;
        renderPass = m_RenderTarget.GetFloatRenderPass(
            colorFormat, specification.DepthFormat != RHIDepthFormat::None);
    }
    if (pipeline->Init(GetDevice().GetHandle(), renderPass, colorFormat, specification) == false)
    {
        return nullptr;
    }
    pipeline->SetLifetime(identity, true, true);
    m_GraphicsPipelineCache.Remember(identity, pipeline);
    m_GraphicsPipelines.push_back(pipeline);
    return pipeline;
}

bool VulkanSceneContext::BindGraphicsPipeline(const Ref<RHIGraphicsPipeline>& pipeline)
{
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || pipeline == nullptr ||
        (m_SwapChainRenderPassActive == false && m_ActiveOffscreenRenderTarget == nullptr))
    {
        return false;
    }
    auto nativePipeline = std::dynamic_pointer_cast<VulkanGraphicsPipeline>(pipeline);
    if (nativePipeline == nullptr || nativePipeline->IsValid() == false ||
        nativePipeline->IsCompatibleWith(GetIdentity()) == false)
    {
        return false;
    }

    if ((nativePipeline->GetSpecification().ColorFormat == RHIColorFormat::R32Sint) !=
            m_EntityPickingPassActive ||
        MatchesActiveTarget(nativePipeline->GetSpecification()) == false)
    {
        return false;
    }

    // 別のVkDevice/RenderPassで生成されたPipelineをこのSceneへBindさせません。
    bool owned = false;
    for (const auto& registeredPipeline : m_GraphicsPipelines)
    {
        if (registeredPipeline == nativePipeline)
        {
            owned = true;
            break;
        }
    }
    if (owned == false)
    {
        return false;
    }
    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        nativePipeline->GetHandle());
    m_BoundGraphicsPipeline = nativePipeline;
    // 前のPipelineで設定した値を、未設定のまま次のDrawへ使用しません。
    m_MaterialConstantsReady = false;
    m_NormalTransformReady = false;
    m_ScreenPassReady = false;
    return true;
}

bool VulkanSceneContext::MatchesActiveTarget(const RHIGraphicsPipelineSpecification& specification) const
{
    const RHITextureFormat target = m_ActiveOffscreenRenderTarget != nullptr ?
        m_ActiveOffscreenRenderTarget->GetSpecification().ColorFormat : RHITextureFormat::RGBA8;
    if (IsRHIFloatTextureFormat(target) == false)
    {
        // 表示用Targetの残りの形式は、Pipeline生成時にSwapChainの形式と一致を確認済みです。
        return IsRHIFloatColorFormat(specification.ColorFormat) == false;
    }
    return specification.ColorFormat ==
            (target == RHITextureFormat::R16F ? RHIColorFormat::R16Float : RHIColorFormat::R32Float) &&
        (specification.DepthFormat != RHIDepthFormat::None) ==
            m_ActiveOffscreenRenderTarget->GetSpecification().EnableDepth;
}

bool VulkanSceneContext::BindScreenPass(const Ref<RHITexture>& first,
    const Ref<RHITexture>& second, const RHIScreenPassConstants& constants)
{
    const VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    m_ScreenPassReady = false;
    if (commandBuffer == VK_NULL_HANDLE || m_BoundGraphicsPipeline == nullptr ||
        m_BoundGraphicsPipeline->IsValid() == false ||
        m_BoundGraphicsPipeline->GetSpecification().BindingLayout != RHIGraphicsBindingLayout::ScreenPass ||
        (first != nullptr && BindTexture(first, 0u) == false) ||
        (second != nullptr && BindTexture(second, 1u) == false))
    {
        return false;
    }
    vkCmdPushConstants(commandBuffer, m_BoundGraphicsPipeline->GetLayout(),
        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0u,
        static_cast<uint32_t>(sizeof(constants)), constants.data());
    m_ScreenPassReady = true;
    return true;
}

bool VulkanSceneContext::Draw(uint32_t vertexCount)
{
    const VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || m_BoundGraphicsPipeline == nullptr ||
        m_BoundGraphicsPipeline->IsValid() == false || m_ScreenPassReady == false ||
        m_BoundGraphicsPipeline->GetSpecification().VertexBindings.empty() == false ||
        IsSceneVertexCountValid(vertexCount, m_BoundGraphicsPipeline->GetSpecification().Topology) == false)
    {
        return false;
    }
    vkCmdDraw(commandBuffer, vertexCount, 1u, 0u, 0u);
    return true;
}

bool VulkanSceneContext::BindTextureDescriptor(VkDescriptorSet descriptorSet, uint32_t set)
{
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || descriptorSet == VK_NULL_HANDLE ||
        m_BoundGraphicsPipeline == nullptr ||
        m_BoundGraphicsPipeline->IsValid() == false)
    {
        return false;
    }
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_BoundGraphicsPipeline->GetLayout(), set, 1, &descriptorSet,
        0, nullptr);
    return true;
}

bool VulkanSceneContext::RebuildTextureDescriptors(
    const std::vector<Ref<RHITexture>>& textures, const Ref<RHIGraphicsPipeline>& pipeline)
{
    if (textures.empty() == true || pipeline == nullptr ||
        GetIdentity().IsLive() == false ||
        textures.size() > std::numeric_limits<uint32_t>::max())
    {
        return false;
    }
    if (GetActiveCommandBuffer() != VK_NULL_HANDLE)
    {
        return false;
    }
    const auto native = std::dynamic_pointer_cast<VulkanGraphicsPipeline>(pipeline);
    if (native == nullptr || native->IsCompatibleWith(GetIdentity()) == false ||
        native->GetTextureSetLayout() == VK_NULL_HANDLE)
    {
        return false;
    }

    // Surface / Debug / UIはPrepareFrame中に順番にTextureを準備します。
    // 後段のPipelineが先に準備したTexture集合を置換すると、Draw時のBindTextureが
    // Surface Textureを解決できなくなるため、現在のDescriptor集合へ不足分だけ統合します。
    // Resizeで交換されたoff-screen TargetはFence完了後にColor Imageを無効化します。
    // Descriptor Cacheの強参照だけが残ったTextureはここで除外し、破棄済みImageViewを
    // 次のDescriptor Setへ書き戻さないようにします。
    std::vector<Ref<RHITexture>> mergedTextures;
    mergedTextures.reserve(m_DescriptorTextures.size() + textures.size());
    bool requiresRebuild = m_TextureDescriptorPool == VK_NULL_HANDLE;
    for (const Ref<RHITexture>& texture : m_DescriptorTextures)
    {
        const auto nativeTexture =
            std::dynamic_pointer_cast<VulkanSceneRHITexture>(texture);
        if (nativeTexture == nullptr || nativeTexture->IsCompatibleWith(GetIdentity()) == false ||
            nativeTexture->GetNativeTexture().IsValid() == false ||
            nativeTexture->GetNativeTexture().GetDeviceHandle() != GetDevice().GetHandle())
        {
            requiresRebuild = true;
            continue;
        }
        mergedTextures.push_back(texture);
    }
    for (const Ref<RHITexture>& texture : textures)
    {
        const auto nativeTexture =
            std::dynamic_pointer_cast<VulkanSceneRHITexture>(texture);
        if (nativeTexture == nullptr || nativeTexture->IsCompatibleWith(GetIdentity()) == false ||
            nativeTexture->GetNativeTexture().IsValid() == false ||
            nativeTexture->GetNativeTexture().GetDeviceHandle() != GetDevice().GetHandle())
        {
            return false;
        }
        bool found = false;
        for (const Ref<RHITexture>& prepared : mergedTextures)
        {
            if (prepared == texture)
            {
                found = true;
                break;
            }
        }
        if (found == false)
        {
            mergedTextures.push_back(texture);
            requiresRebuild = true;
        }
    }

    if (mergedTextures.size() > std::numeric_limits<uint32_t>::max())
    {
        return false;
    }

    // 各Explicit Pipelineのset=0/binding=0は同じCombined Image Sampler契約です。
    // Texture集合が既に揃っていれば、互換なPipelineごとにPoolを作り直す必要はありません。
    if (requiresRebuild == false)
    {
        return true;
    }

    // Poolを差し替えるため、旧Descriptorを参照するGPU仕事の完了を確認します。
    if (m_TextureDescriptorPool != VK_NULL_HANDLE && GetDevice().WaitIdle() == false)
    {
        return false;
    }
    // 既存Poolを残したまま新Poolを構築し、途中失敗でも既存Meshの描画を維持します。
    // 旧Descriptorを参照するGPU処理は上記WaitIdleで完了済みです。
    const VkDevice device = GetDevice().GetHandle();
    VkDescriptorPool newPool = VK_NULL_HANDLE;
    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = static_cast<uint32_t>(mergedTextures.size());
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = static_cast<uint32_t>(mergedTextures.size());
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    if (vkCreateDescriptorPool(device, &poolInfo, nullptr, &newPool) != VK_SUCCESS)
    {
        return false;
    }
    const VkDescriptorSetLayout layout = native->GetTextureSetLayout();
    std::vector<VkDescriptorSetLayout> layouts(mergedTextures.size(), layout);
    std::vector<VkDescriptorSet> descriptors(mergedTextures.size(), VK_NULL_HANDLE);
    VkDescriptorSetAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocation.descriptorPool = newPool;
    allocation.descriptorSetCount = static_cast<uint32_t>(layouts.size());
    allocation.pSetLayouts = layouts.data();
    if (vkAllocateDescriptorSets(device, &allocation, descriptors.data()) != VK_SUCCESS)
    {
        vkDestroyDescriptorPool(device, newPool, nullptr);
        return false;
    }
    for (std::size_t index = 0; index < mergedTextures.size(); ++index)
    {
        const auto nativeTexture =
            std::dynamic_pointer_cast<VulkanSceneRHITexture>(mergedTextures[index]);
        if (nativeTexture == nullptr ||
            nativeTexture->GetNativeTexture().IsValid() == false ||
            nativeTexture->GetNativeTexture().GetDeviceHandle() != GetDevice().GetHandle())
        {
            vkDestroyDescriptorPool(device, newPool, nullptr);
            return false;
        }
        VkDescriptorImageInfo image{};
        image.sampler = nativeTexture->GetNativeTexture().GetSampler();
        image.imageView = nativeTexture->GetNativeTexture().GetView();
        image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptors[index];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    // すべて成功した場合だけ旧Poolを破棄し、登録済みTextureのBindingを切り替えます。
    DestroyTextureDescriptors();
    m_TextureDescriptorPool = newPool;
    m_TextureDescriptorPipeline = native;
    m_TextureDescriptors.resize(descriptors.size());
    m_DescriptorTextures = mergedTextures;
    for (std::size_t index = 0; index < mergedTextures.size(); ++index)
    {
        m_TextureDescriptors[index] = descriptors[index];
    }
    return true;
}

void VulkanSceneContext::DestroyTextureDescriptors()
{
    if (m_TextureDescriptorPool != VK_NULL_HANDLE &&
        GetDevice().IsValid() == true)
    {
        vkDestroyDescriptorPool(GetDevice().GetHandle(),
            m_TextureDescriptorPool, nullptr);
    }
    m_TextureDescriptorPool = VK_NULL_HANDLE;
    m_TextureDescriptorPipeline.reset();
    m_TextureDescriptors.clear();
    m_DescriptorTextures.clear();
}

bool VulkanSceneContext::BindTexture(const Ref<RHITexture>& texture, uint32_t set)
{
    const auto native = std::dynamic_pointer_cast<VulkanSceneRHITexture>(texture);
    if (native == nullptr || native->IsCompatibleWith(GetIdentity()) == false ||
        native->GetNativeTexture().IsValid() == false ||
        // 書き込み中のColor Attachmentは、End後にShader読み取り用Layoutへ戻るまで参照できません。
        (m_ActiveOffscreenRenderTarget != nullptr &&
            m_ActiveOffscreenRenderTarget->GetColorAttachment() == texture))
    {
        return false;
    }
    for (std::size_t index = 0; index < m_DescriptorTextures.size(); ++index)
    {
        if (m_DescriptorTextures[index] == texture)
        {
            return BindTextureDescriptor(m_TextureDescriptors[index], set);
        }
    }
    return false;
}

bool VulkanSceneContext::SetMaterialTint(const std::array<float, 4>& tint)
{
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || m_BoundGraphicsPipeline == nullptr ||
        m_BoundGraphicsPipeline->IsValid() == false)
    {
        return false;
    }
    // PipelineLayoutでは80byte Blockを両Stageへ公開しているため、部分更新でも
    // Rangeと同じStage maskを指定します。書き込み先はMaterial用16byteだけです。
    vkCmdPushConstants(commandBuffer, m_BoundGraphicsPipeline->GetLayout(),
        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, sizeof(float) * 16,
        static_cast<uint32_t>(sizeof(float) * tint.size()), tint.data());
    return true;
}

bool VulkanSceneContext::ReserveMaterialConstants(uint32_t drawCount)
{
    if (m_FrameActive == true || drawCount > std::numeric_limits<uint32_t>::max() - m_PendingMaterialDraws)
    {
        return false;
    }
    m_PendingMaterialDraws += drawCount;
    return true;
}

bool VulkanSceneContext::UsesMaterialConstants() const
{
    return m_BoundGraphicsPipeline != nullptr && m_BoundGraphicsPipeline->IsValid() == true &&
        m_BoundGraphicsPipeline->GetSpecification().BindingLayout ==
            RHIGraphicsBindingLayout::SceneMaterialConstants;
}

bool VulkanSceneContext::SetMaterialConstants(const RHIMaterialProperties& material)
{
    if (GetActiveCommandBuffer() == VK_NULL_HANDLE || UsesMaterialConstants() == false)
    {
        return false;
    }
    const auto normalTransform = m_MaterialConstants.NormalTransform;
    m_MaterialConstants = BuildRHISceneMaterialConstants(material);
    m_MaterialConstants.NormalTransform = normalTransform;
    m_MaterialConstantsReady = true;
    return true;
}

bool VulkanSceneContext::SetNormalTransform(
    const std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>& transform)
{
    if (GetActiveCommandBuffer() == VK_NULL_HANDLE || UsesMaterialConstants() == false)
    {
        return false;
    }
    m_MaterialConstants.NormalTransform = transform;
    m_NormalTransformReady = true;
    return true;
}

bool VulkanSceneContext::BindMaterialConstants(VkCommandBuffer commandBuffer)
{
    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    uint32_t offset = 0;
    if (m_MaterialConstantsReady == false || m_NormalTransformReady == false ||
        m_MaterialConstantBuffer.Write(m_ActiveFrame, m_MaterialConstants,
            descriptorSet, offset) == false)
    {
        return false;
    }
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        m_BoundGraphicsPipeline->GetLayout(), 1, 1, &descriptorSet, 1, &offset);
    return true;
}

bool VulkanSceneContext::SetClipTransform(const std::array<float, 16>& model)
{
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || m_BoundGraphicsPipeline == nullptr ||
        m_BoundGraphicsPipeline->IsValid() == false)
    {
        return false;
    }
    // Model/View/Projectionを合成した行列をCommand Bufferへコピーします。
    // Push Constant Range全体のStage maskと一致させつつ、先頭64byteだけを更新します。
    vkCmdPushConstants(commandBuffer, m_BoundGraphicsPipeline->GetLayout(),
        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
        static_cast<uint32_t>(sizeof(float) * model.size()),
        model.data());
    return true;
}

bool VulkanSceneContext::DrawIndexed(const VulkanSceneBuffer& vertexBuffer,
    const VulkanSceneBuffer& indexBuffer, uint32_t indexCount,
    bool usePipelineVertexStride, uint32_t firstIndex)
{
    VkCommandBuffer commandBuffer = GetActiveCommandBuffer();
    if (commandBuffer == VK_NULL_HANDLE || m_BoundGraphicsPipeline == nullptr ||
        m_BoundGraphicsPipeline->IsValid() == false ||
        vertexBuffer.IsValid() == false || indexBuffer.IsValid() == false ||
        vertexBuffer.IsIndexBuffer() == true || indexBuffer.IsIndexBuffer() == false ||
        vertexBuffer.GetDeviceHandle() != GetDevice().GetHandle() ||
        indexBuffer.GetDeviceHandle() != GetDevice().GetHandle())
    {
        return false;
    }
    const uint32_t drawCount = usePipelineVertexStride == false && indexCount == 0 ?
        indexBuffer.GetIndexCount() : indexCount;
    if ((usePipelineVertexStride && IsSceneIndexRangeValid(indexBuffer.GetIndexCount(), firstIndex,
            drawCount, m_BoundGraphicsPipeline->GetSpecification().Topology) == false) ||
        drawCount == 0 || firstIndex > indexBuffer.GetIndexCount() ||
        drawCount > indexBuffer.GetIndexCount() - firstIndex)
    {
        return false;
    }

    // 現在のSceneBufferはVertex 1本、uint32_t Indexのみをサポートします。
    // Pipelineの入力宣言とBufferのStrideが一致することを記録前に確認します。
    const auto& bindings = m_BoundGraphicsPipeline->GetSpecification().VertexBindings;
    // 共通RHIBufferのVertexはbyte単位で確保されるため、描画に必要なStrideは
    // 現在Bind中のPipelineのBinding 0から取得します。native経路は保持Strideを検証します。
    if (bindings.size() != 1 || bindings[0].Binding != 0 ||
        bindings[0].Stride == 0)
    {
        return false;
    }
    const uint32_t vertexStride = usePipelineVertexStride == true ?
        bindings[0].Stride : vertexBuffer.GetVertexStride();
    if (vertexStride == 0 ||
        (usePipelineVertexStride == true && vertexBuffer.GetVertexStride() != 1) ||
        vertexBuffer.GetCapacity() % vertexStride != 0 ||
        bindings[0].Stride != vertexStride)
    {
        return false;
    }
    if (m_BoundGraphicsPipeline->GetSpecification().BindingLayout == RHIGraphicsBindingLayout::ScreenPass &&
        m_ScreenPassReady == false)
    {
        return false;
    }
    if (UsesMaterialConstants() == true && BindMaterialConstants(commandBuffer) == false)
    {
        return false;
    }
    const VkBuffer vertex = vertexBuffer.GetHandle();
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertex, &offset);
    vkCmdBindIndexBuffer(commandBuffer, indexBuffer.GetHandle(), 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(commandBuffer, drawCount, 1, firstIndex, 0, 0);
    return true;
}

bool VulkanSceneContext::SynchronizeBufferAccess(
    const VulkanSceneRHIBuffer& buffer)
{
    // Host CoherentはGPUとの競合を防ぎません。Frame外で、更新対象Bufferを
    // 実際に参照したSubmit済みSlotだけを調べ、対応するFenceを待機します。
    if (buffer.IsCompatibleWith(GetIdentity()) == false || m_FrameActive == true ||
        m_FrameSubmitted == true || m_FrameSync.IsValid() == false ||
        m_RecordedBuffers.size() != m_FrameSync.GetFrameCount() ||
        m_SubmittedBufferFrames.size() != m_FrameSync.GetFrameCount())
    {
        return false;
    }

    std::vector<VkFence> fences;
    for (uint32_t frame = 0; frame < m_FrameSync.GetFrameCount(); ++frame)
    {
        if (m_SubmittedBufferFrames[frame] == false)
        {
            continue;
        }

        // Frame内で同じBufferを何度Drawしてもキーは一度だけ登録されます。
        // 強参照がキーのResource寿命を保持するため、アドレスの再利用は起きません。
        if (m_RecordedBuffers[frame].find(&buffer) ==
            m_RecordedBuffers[frame].end())
        {
            continue;
        }

        const VkFence fence = m_FrameSync.GetFenceForFrame(frame);
        if (fence == VK_NULL_HANDLE)
        {
            return false;
        }
        fences.push_back(fence);
    }

    if (fences.empty() == false &&
        vkWaitForFences(GetDevice().GetHandle(),
            static_cast<uint32_t>(fences.size()), fences.data(), VK_TRUE,
            std::numeric_limits<uint64_t>::max()) != VK_SUCCESS)
    {
        return false;
    }

    // 他のBufferは同じSlotでまだGPU使用中の可能性があるため、
    // Slot全体の参照とSubmit状態は変更しません。BeginFrameのFence待機後に回収します。
    return true;
}

void VulkanSceneContext::RetainDrawBuffers(
    const Ref<RHIBuffer>& vertex, const Ref<RHIBuffer>& index)
{
    if (m_FrameActive == false || m_ActiveFrame >= m_RecordedBuffers.size())
    {
        return;
    }
    // 同一Bufferが複数DrawやVertex/Indexの両方で指定されても、
    // Frame Slot内で強参照は一つだけ保持し、Fence検索を重複させません。
    auto& recorded = m_RecordedBuffers[m_ActiveFrame];
    if (vertex != nullptr && recorded.find(vertex.get()) == recorded.end())
    {
        recorded.emplace(vertex.get(), vertex);
    }
    if (index != nullptr && recorded.find(index.get()) == recorded.end())
    {
        recorded.emplace(index.get(), index);
    }
}

void VulkanSceneContext::RegisterBuffer(const Ref<VulkanSceneRHIBuffer>& buffer)
{
    if (buffer == nullptr)
    {
        return;
    }
    // 破棄済みのweak参照は登録時に整理し、長時間のBuffer生成でも増加を抑えます。
    for (auto iterator = m_Buffers.begin(); iterator != m_Buffers.end();)
    {
        if (iterator->expired() == true)
        {
            iterator = m_Buffers.erase(iterator);
        }
        else
        {
            ++iterator;
        }
    }
    m_Buffers.push_back(buffer);
}

void VulkanSceneContext::RegisterTexture(
    const Ref<VulkanSceneRHITexture>& texture)
{
    if (texture == nullptr)
    {
        return;
    }
    // 破棄済みTextureの弱参照を整理し、Contextは所有権を奪いません。
    for (auto iterator = m_Textures.begin(); iterator != m_Textures.end();)
    {
        if (iterator->expired() == true)
        {
            iterator = m_Textures.erase(iterator);
        }
        else
        {
            ++iterator;
        }
    }
    m_Textures.push_back(texture);
}

void VulkanSceneContext::RegisterOffscreenRenderTarget(
    const Ref<VulkanOffscreenRenderTarget>& renderTarget)
{
    if (renderTarget == nullptr)
    {
        return;
    }
    for (auto iterator = m_OffscreenRenderTargets.begin();
        iterator != m_OffscreenRenderTargets.end();)
    {
        if (iterator->expired() == true)
        {
            iterator = m_OffscreenRenderTargets.erase(iterator);
        }
        else
        {
            ++iterator;
        }
    }
    m_OffscreenRenderTargets.push_back(renderTarget);
}

void VulkanSceneContext::CompleteComputeWork(bool gpuCompleted)
{
    for (std::size_t slot = 0; slot < m_RecordedComputeWork.size(); ++slot)
    {
        if (m_RecordedComputeWork[slot] != nullptr)
        {
            m_RecordedComputeWork[slot]->Complete(gpuCompleted && m_SubmittedBufferFrames[slot]);
        }
    }
    m_RecordedComputeWork.clear();
}

void VulkanSceneContext::Shutdown()
{
    // 終了通知からの再入でも、このContextへ新規Resourceを発行しません。
    m_ContextLifetime.reset();
    const bool gpuCompleted = m_Instance != nullptr && m_Instance->IsValid() == true &&
        GetDevice().WaitIdle();
    CompleteComputeWork(gpuCompleted);
    if (m_PendingComputeWork != nullptr)
    {
        m_PendingComputeWork->Complete(false);
        m_PendingComputeWork.reset();
    }
    m_RecordingCompute = false;
    // Device破棄前に、外部がRefを保持しているBufferもnative handleを解放します。
    // WaitIdle済みであることを前提にするため、Buffer側で再度同期しません。
    for (const auto& weakBuffer : m_Buffers)
    {
        auto buffer = weakBuffer.lock();
        if (buffer != nullptr)
        {
            buffer->InvalidateAfterDeviceIdle();
        }
    }
    m_Buffers.clear();
    // Descriptorが参照するImageView/Samplerより先にPoolを解放します。
    DestroyTextureDescriptors();
    m_MaterialConstantBuffer.Shutdown();
    m_TimestampQueries.Shutdown();
    m_PendingMaterialDraws = 0;
    // off-screen FramebufferはScene RenderPassを借用するため、RenderPassより先に破棄します。
    for (const auto& weakTarget : m_OffscreenRenderTargets)
    {
        auto target = weakTarget.lock();
        if (target != nullptr)
        {
            target->Shutdown();
        }
    }
    m_OffscreenRenderTargets.clear();
    m_RecordedOffscreenRenderTargets.clear();
    m_ActiveOffscreenRenderTarget.reset();
    // VkDeviceを破棄する前に外部RefのVkImage/ImageView/Samplerを解放します。
    for (const auto& weakTexture : m_Textures)
    {
        auto texture = weakTexture.lock();
        if (texture != nullptr)
        {
            texture->Shutdown();
        }
    }
    m_Textures.clear();
    m_RecordedBuffers.clear();
    m_SubmittedBufferFrames.clear();
    m_FrameActive = false;
    m_FrameSubmitted = false;
    m_SwapChainRenderPassActive = false;
    m_EntityPickingPassActive = false;
    m_OffscreenSequenceActive = false;
    m_FatalError = false;
    m_ActiveFrame = 0;
    m_BoundGraphicsPipeline.reset();
    // 外部Refが残っていてもVkDevice破棄後のDestructorでVulkanを呼ばせません。
    for (const auto& pipeline : m_GraphicsPipelines)
    {
        if (pipeline != nullptr)
        {
            pipeline->Shutdown();
        }
    }
    m_GraphicsPipelineCache.Clear();
    m_GraphicsPipelines.clear();
    m_FrameSync.Shutdown();
    m_CommandBuffers.clear();
    m_RenderTarget.Shutdown();
    m_SwapChain.Shutdown();
    m_Surface.Shutdown();
    m_SharingDomain.reset();
    m_ComputeDevice.reset();
    m_Instance.reset();
}
} // namespace Raven
