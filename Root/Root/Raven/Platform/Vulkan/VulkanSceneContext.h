#pragma once

#include "Raven/Renderer/RHI/RHIBuffer.h"
#include "Raven/Renderer/RHI/RHITexture.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include "VulkanCommandBuffer.h"
#include "VulkanCompute.h"
#include "VulkanFrameRenderer.h"
#include "VulkanFrameSync.h"
#include "VulkanGraphicsPipeline.h"
#include "VulkanInstance.h"
#include "VulkanMaterialConstantBuffer.h"
#include "VulkanSceneRenderTarget.h"
#include "VulkanSceneBuffer.h"
#include "VulkanSurface.h"
#include "VulkanSwapChain.h"
#include "VulkanTimestampQueries.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Raven
{
class VulkanSceneRHIBuffer;
class VulkanSceneRHITexture;
class VulkanOffscreenRenderTarget;

// Scene専用のVulkan Frame Contextです。Clear DemoとはGPU Resourceを共有しません。
// VulkanSceneRuntimeが所有し、ApplicationのExplicit Scene経路からFrame境界を借用します。
class VulkanSceneContext final : public RHISceneFrameLifecycle, public VulkanComputeHost
{
public:
    ~VulkanSceneContext() override;

    // Instance/Device/Queueを共有し、Surface/SwapChain/Frame資源はWindowごとに所有します。
    bool Init(Window& window, VulkanSceneContext* sharedContext = nullptr,
        VkFormat preferredSurfaceFormat = VK_FORMAT_UNDEFINED);
    RHIFrameResult BeginFrame() override;
    bool QueueComputeWork(const Ref<RHIComputeFrameWork>& work) override;
    // 命令の記録中は、PipelineとResourceを作成できません。
    bool CanPrepareComputeResources() const override { return GetActiveCommandBuffer() == VK_NULL_HANDLE; }
    // 計算は予約したFrameだけで記録するため、直接記録できるFrameはありません。
    RHIExplicitComputeFrame* GetImmediateComputeFrame() override { return nullptr; }
    VkCommandBuffer GetComputeCommandBuffer() const override;
    bool CanDrawComputeIndirect(const RHIComputeFrameWork* pWork) const override;
    const Ref<VulkanComputeDevice>& GetComputeDevice() const override { return m_ComputeDevice; }
    RHIFrameResult EndFrame() override;
    void AbortFrame() override;
    RHIFrameResult Present() override;
    bool Resize(uint32_t width, uint32_t height) override;
    void Shutdown();
    RHIContextIdentity GetIdentity() const override;

    // 更新対象Bufferを参照するSubmit済みFrameのFenceだけを待機します。
    // Frame記録中・Submit済みPresent前は更新を許可しません。
    bool SynchronizeBufferAccess(const VulkanSceneRHIBuffer& buffer);
    void RegisterBuffer(const Ref<VulkanSceneRHIBuffer>& buffer);
    void RegisterTexture(const Ref<VulkanSceneRHITexture>& texture);
    void RegisterOffscreenRenderTarget(
        const Ref<VulkanOffscreenRenderTarget>& renderTarget);
    void RetainDrawBuffers(const Ref<RHIBuffer>& vertex, const Ref<RHIBuffer>& index);

    // RenderPass内のDynamic Viewport/Scissorを記録します。Pipeline側でDynamic Stateが必要です。
    bool SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height);
    bool DisableScissor();
    void SetClearColor(const float color[4]);
    // RenderPass中にColor Attachment全体を消去します。Frame外・Submit後は失敗します。
    // BeginFrame時のLoadOp Clearとは別に、Scene描画命令としてClearを発行する入口です。
    bool ClearColorAttachment(const float color[4]);
    // GPU Capture/診断用。Main Colorをtightly packed RGBA/BGRA 8bit列としてコピーします。
    // 呼び出し側はTRANSFER_DST Bufferを同じDeviceで生成し、Submit完了まで保持してください。
    // CPU読み取りはFrame Submit後のFence/WaitIdle完了後のみ許可します。Frame外・off-screen中は失敗します。
    bool CopyColorToBuffer(VkBuffer destination, VkDeviceSize destinationSize);
    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const float clearColor[4]);
    bool EndOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget);
    // 連続するoff-screen Passの間、SwapChainのRenderPassを閉じたままにします。
    // BeginでStore、EndでLoadするため、Pass数によらずMainの再開は1回です。
    bool BeginOffscreenSequence();
    bool EndOffscreenSequence();
    // 現在のFrameのGPU時間を区間計測します。計測できない場合もworkを実行します。
    bool MeasureGpuTime(const std::function<bool()>& work, Ref<RHIComputeTimestamp>& timestamp);
    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request);
    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request);
    bool SetEntityID(std::int32_t entityID);
    VkCommandBuffer GetActiveCommandBuffer() const override;

    // Scene RenderPassと同じDevice/Color FormatでPipelineを生成します。
    // Resize時はnative Pipelineを無効化するため、呼び出し元は再生成してください。
    Ref<RHIGraphicsPipeline> CreateGraphicsPipeline(
        const RHIGraphicsPipelineSpecification& specification);
    // BeginFrame～EndFrameのRenderPass内だけで描画命令を記録します。
    // PipelineはこのContextで生成されたものに限定します。
    bool BindGraphicsPipeline(const Ref<RHIGraphicsPipeline>& pipeline);
    // Bind済みPipelineのVertex Shaderへcolumn-major Model-View-Projection行列を設定します。
    // Fragment ShaderへMesh別Tint RGBAをPushします。
    // set=0/binding=0のTexture Descriptorを現在のGraphics PipelineへBindします。
    bool BindTextureDescriptor(VkDescriptorSet descriptorSet, uint32_t set = 0u);
    // Sceneから受け取った共通TextureのDescriptorをBackendが一括管理します。
    // Frame外でのみ再構築し、失敗時は旧Bindingを維持します。
    bool RebuildTextureDescriptors(const std::vector<Ref<RHITexture>>& textures,
        const Ref<RHIGraphicsPipeline>& pipeline);
    void DestroyTextureDescriptors();
    bool HasTextureDescriptors() const { return m_TextureDescriptorPool != VK_NULL_HANDLE; }
    // 共通Textureの同一性で解決し、SceneへDescriptor番号を公開しません。
    bool BindTexture(const Ref<RHITexture>& texture, uint32_t set = 0u);
    // ScreenPass契約のPipelineへTexture 2枚と80byteの定数を渡します。
    bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants);
    bool Draw(uint32_t vertexCount);
    bool SetMaterialTint(const std::array<float, 4>& tint);
    bool SetClipTransform(const std::array<float, 16>& model);
    // 次のBeginFrameでFrame Slotへ確保する、Material定数Blockの件数を加算します。Frame外専用です。
    bool ReserveMaterialConstants(uint32_t drawCount);
    // SceneMaterialConstants契約のPipelineへ渡す値です。DrawIndexedで1件としてBufferへ書き込みます。
    bool SetMaterialConstants(const RHIMaterialProperties& material);
    bool SetNormalTransform(
        const std::array<float, RHISceneMaterialConstants::NormalTransformFloatCount>& transform);
    // 現在のPipelineがMaterial定数を受け取る契約かを返します。
    bool UsesMaterialConstants() const;
    bool DrawIndexed(const VulkanSceneBuffer& vertexBuffer,
        const VulkanSceneBuffer& indexBuffer, uint32_t indexCount = 0,
        bool usePipelineVertexStride = false, uint32_t firstIndex = 0);
    // Scene Buffer生成と検証用。Deviceは共有所有しますが、このContextが登録した
    // Resourceは自身のShutdownで無効化します。借用参照をShutdown後まで保持しないでください。
    const VulkanDevice& GetDevice() const;
    VkFormat GetColorFormat() const { return m_SwapChain.GetColorAttachmentFormat(); }
    VkFormat GetSurfaceFormat() const { return m_SwapChain.GetImageFormat(); }
    VkRenderPass GetRenderPass() const { return m_RenderTarget.GetRenderPass(); }
    VkRenderPass GetPickingRenderPass() const { return m_RenderTarget.GetPickingRenderPass(); }
    VkRenderPass GetFloatRenderPass(VkFormat colorFormat, bool hasDepth) const
    {
        return m_RenderTarget.GetFloatRenderPass(colorFormat, hasDepth);
    }
    uint32_t GetFrameSlotCount() const { return m_FrameSync.GetFrameCount(); }
    VkExtent2D GetExtent() const { return m_SwapChain.GetExtent(); }

private:
    void CompleteComputeWork(bool gpuCompleted);
    VkExtent2D GetActiveRenderExtent() const;
    // 最後のSurfaceとGPU資源の解放までInstance/Deviceを共有所有します。
    Ref<VulkanInstance> m_Instance;
    Ref<VulkanComputeDevice> m_ComputeDevice;
    RHILifetimeToken m_SharingDomain;
    RHILifetimeToken m_ContextLifetime;
    VulkanSurface m_Surface;
    VulkanSwapChain m_SwapChain;
    VulkanFrameSync m_FrameSync;
    VulkanFrameRenderer m_FrameRenderer;
    VulkanSceneRenderTarget m_RenderTarget;
    // Submit後もGPUが参照するため、Fence完了までPipelineを強参照で保持します。
    // Resize/ShutdownではWaitIdle後にnative handleを破棄します。
    std::vector<Ref<VulkanGraphicsPipeline>> m_GraphicsPipelines;
    RHIGraphicsPipelineCache m_GraphicsPipelineCache;
    // 外部RefがDeviceより長生きしてもnative Bufferを安全に無効化するため追跡します。
    std::vector<std::weak_ptr<VulkanSceneRHIBuffer>> m_Buffers;
    // 外部RHITextureのRefがContextより長生きしてもDevice破棄前に無効化します。
    std::vector<std::weak_ptr<VulkanSceneRHITexture>> m_Textures;
    // Frame SlotごとにBufferを一度だけ強参照します。キーは検索専用で、
    // 値のRefが実体を保持するためFence完了までポインタが無効になりません。
    using RecordedBufferSet = std::unordered_map<const RHIBuffer*, Ref<RHIBuffer>>;
    std::vector<RecordedBufferSet> m_RecordedBuffers;
    // Reset前の初期Signal FenceはSubmit済みとして扱わないよう区別します。
    std::vector<bool> m_SubmittedBufferFrames;
    std::vector<Ref<RHIComputeFrameWork>> m_RecordedComputeWork;
    Ref<RHIComputeFrameWork> m_PendingComputeWork;
    bool m_RecordingCompute = false;
    // Framebuffer/DepthをColor Textureと同じFence完了まで保持します。
    std::vector<std::vector<Ref<RHIOffscreenRenderTarget>>>
        m_RecordedOffscreenRenderTargets;
    // Resize/Shutdownで借用RenderPassより先にnative Framebufferを無効化します。
    std::vector<std::weak_ptr<VulkanOffscreenRenderTarget>>
        m_OffscreenRenderTargets;
    Ref<RHIOffscreenRenderTarget> m_ActiveOffscreenRenderTarget;
    Ref<VulkanGraphicsPipeline> m_BoundGraphicsPipeline;
    bool BindMaterialConstants(VkCommandBuffer commandBuffer);
    // 現在のRenderPassが受け付けるAttachment構成のPipelineかを返します。
    bool MatchesActiveTarget(const RHIGraphicsPipelineSpecification& specification) const;
    bool ResumeSwapChainPass();
    VulkanTimestampQueries m_TimestampQueries;
    // Frame Slot別の領域へ、Fence完了後のFrame記録中だけ書き込みます。
    VulkanMaterialConstantBuffer m_MaterialConstantBuffer;
    RHISceneMaterialConstants m_MaterialConstants;
    uint32_t m_PendingMaterialDraws = 0;
    bool m_MaterialConstantsReady = false;
    bool m_NormalTransformReady = false;
    bool m_ScreenPassReady = false;
    VkDescriptorPool m_TextureDescriptorPool = VK_NULL_HANDLE;
    // 同じPipelineとTexture列ならDescriptor再生成とWaitIdleを省略します。
    Ref<VulkanGraphicsPipeline> m_TextureDescriptorPipeline;
    std::vector<VkDescriptorSet> m_TextureDescriptors;
    std::vector<Ref<RHITexture>> m_DescriptorTextures;
    std::vector<std::unique_ptr<VulkanCommandBuffer>> m_CommandBuffers;
    VkClearColorValue m_ClearColor{};
    uint32_t m_ActiveFrame = 0;
    bool m_VSync = true;
    bool m_FrameActive = false;
    bool m_FrameSubmitted = false;
    bool m_SwapChainRenderPassActive = false;
    bool m_EntityPickingPassActive = false;
    bool m_OffscreenSequenceActive = false;
    // FatalError後は部分的なCommand記録/同期状態を再利用せずShutdownします。
    bool m_FatalError = false;
};
} // namespace Raven
