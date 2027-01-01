#pragma once

#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"

#include "DX12Adapter.h"
#include "DX12CommandList.h"
#include "DX12CommandQueue.h"
#include "DX12Compute.h"
#include "DX12Device.h"
#include "DX12Factory.h"
#include "DX12Fence.h"
#include "DX12FrameRenderer.h"
#include "DX12SwapChain.h"
#include "DX12TimestampQueries.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace Raven
{
class DX12OffscreenRenderTarget;
class DX12SceneRHITexture;
// Clear DemoとGPU Resourceを共有しないDX12 Scene専用Frame Contextです。
// DX12SceneRuntimeが所有し、ApplicationのExplicit Scene経路からFrame境界を借用します。
class DX12SceneContext final : public RHISceneFrameLifecycle, public DX12ComputeHost
{
public:
    ~DX12SceneContext() override;

    // sharedContextのDevice/Queueを共有し、SwapChainとFenceはWindowごとに所有します。
    bool Init(Window& window, DX12SceneContext* sharedContext = nullptr);
    RHIFrameResult BeginFrame() override;
    bool QueueComputeWork(const Ref<RHIComputeFrameWork>& work) override;
    // 命令の記録中は、PipelineとResourceを作成できません。
    bool CanPrepareComputeResources() const override { return GetActiveCommandList() == nullptr; }
    // 計算は予約したFrameだけで記録するため、直接記録できるFrameはありません。
    RHIExplicitComputeFrame* GetImmediateComputeFrame() override { return nullptr; }
    ID3D12GraphicsCommandList* GetComputeCommandList() const override;
    bool CanDrawComputeIndirect(const RHIComputeFrameWork* pWork) const override;
    bool GetGraphicsTimestampFrequency(std::uint64_t& frequency) const override;
    RHIFrameResult EndFrame() override;
    void AbortFrame() override;
    RHIFrameResult Present() override;
    bool Resize(uint32_t width, uint32_t height) override;
    void Shutdown();
    RHIContextIdentity GetIdentity() const override;

    // Scene DrawのRasterizer領域とScissorを同時に設定します。
    bool SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height);
    bool DisableScissor();
    RHIScenePixelRect GetActiveRenderRect() const;
    void SetClearColor(const float color[4]);
    // 描画途中のClearを現在のRTVへ記録します（次FrameのClear色は変更しません）。
    bool ClearColorAttachment(const float color[4]);
    ID3D12GraphicsCommandList* GetActiveCommandList() const override;

    // Scene用Buffer/PipelineはClear DemoとDeviceを共有せず、このContextから生成します。
    // Context終了後に取得したnative pointerを保持しないでください。
    ID3D12Device* GetNativeDevice() const override;

    // Draw命令が参照するBufferを対応FrameのFence完了まで保持します。
    bool RetainDrawBuffers(const Ref<RHIBuffer>& vertexBuffer,
        const Ref<RHIBuffer>& indexBuffer);

    // Pipeline/Root Signature設定後にのみ呼ぶnative Indexed Drawの記録入口です。
    // strideはPipelineのVertex Binding 0と一致させてください。
    bool DrawIndexed(const Ref<RHIBuffer>& vertexBuffer,
        const Ref<RHIBuffer>& indexBuffer, uint32_t stride,
        uint32_t indexCount = 0, uint32_t firstIndex = 0,
        PrimitiveTopology topology = PrimitiveTopology::Triangles);

    // 現在のFrameで設定済みのPipelineを検証してから描画します。
    // PSOが未設定のDrawIndexedInstancedを発行しないための入口です。
    bool BindGraphicsPipeline(ID3D12PipelineState* pipelineState,
        ID3D12RootSignature* rootSignature);
    bool RetainGraphicsPipeline(const Ref<RHIGraphicsPipeline>& pipeline);
    bool IsGraphicsPipelineBound() const;
    bool IsEntityPickingPassActive() const { return m_EntityPickingPassActive; }
    bool SetClipTransform(const std::array<float, 16>& transform);
    bool SetMaterialTint(const std::array<float, 4>& tint);
    // b3のRHISceneMaterialConstantsを、先頭からのfloat単位の位置を指定して部分更新します。
    bool SetMaterialConstants(const float* pValues, uint32_t count, uint32_t offset);
    bool SetEntityID(std::int32_t entityID);
    bool BindTexture(const Ref<RHITexture>& texture);
    // ScreenPass契約のRoot SignatureへTexture 2枚と定数を渡します。secondは省略できます。
    bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants);
    // 頂点Bufferを使わず、頂点番号だけで描画します。
    bool Draw(uint32_t vertexCount, PrimitiveTopology topology);
    // 現在のAttachment構成へ描画できるPipelineかを返します。
    bool MatchesActiveTarget(const RHIGraphicsPipelineSpecification& specification) const;
    // SwapChain Passを一時的に閉じ、同じCommandList内でEditor用off-screen Targetへ切り替えます。
    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const float clearColor[4]);
    // ColorをSRV Sampling可能状態へ戻し、後続UI用にSwapChain Passを再開します。
    bool EndOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget);
    // 連続するoff-screen Passの間、SwapChainのRender Targetを閉じたままにします。
    bool BeginOffscreenSequence();
    bool EndOffscreenSequence();
    // 現在のFrameのGPU時間を区間計測します。計測できない場合もworkを実行します。
    bool MeasureGpuTime(const std::function<bool()>& work, Ref<RHIComputeTimestamp>& timestamp);
    bool BeginEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request);
    bool EndEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request);

private:
    // firstとsecondがこのFrameで読み取れるScene Textureかを確認します。
    Ref<DX12SceneRHITexture> ResolveBindableTexture(const Ref<RHITexture>& texture) const;
    bool ResumeSwapChainPass();

    struct PendingEntityPickingReadback
    {
        Ref<DX12OffscreenRenderTarget> Target;
        std::uint64_t Sequence = 0u;
        std::uint32_t Slot = 0u;
    };

    struct FrameResource
    {
        std::unique_ptr<DX12CommandList> CommandList;
        uint64_t FenceValue = 0;
        std::vector<Ref<RHIBuffer>> RetainedBuffers;
        std::vector<Ref<RHIGraphicsPipeline>> RetainedPipelines;
        std::vector<Ref<RHITexture>> RetainedTextures;
        std::vector<Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>> RetainedDescriptorHeaps;
        std::vector<Ref<RHIOffscreenRenderTarget>> RetainedRenderTargets;
        std::vector<PendingEntityPickingReadback> PendingPickingReadbacks;
        Ref<RHIComputeFrameWork> ComputeWork;
        bool ComputeSubmitted = false;
    };

    // 最後のWindow ContextのFence待機/Frame解放後にDeviceを破棄します。
    // 宣言順の逆順でQueue→Device→Factoryが解放されます。
    struct SharedDeviceState
    {
        DX12Factory Factory;
        DX12Adapter Adapters;
        DX12Device Device;
        DX12CommandQueue Queue;
        // GPU Fenceを待った後、native Deviceより先にAssetのCache参照を外します。
        RHILifetimeToken Lifetime = CreateRHILifetimeToken();
    };
    std::shared_ptr<SharedDeviceState> m_Shared;
    RHILifetimeToken m_ContextLifetime;
    DX12SwapChain m_SwapChain;
    DX12Fence m_Fence;
    Ref<RHIComputeFrameWork> m_PendingComputeWork;
    bool m_RecordingCompute = false;
    DX12FrameRenderer m_FrameRenderer;
    DX12TimestampQueries m_TimestampQueries;
    std::vector<FrameResource> m_Frames;
    uint32_t m_CurrentFrame = 0;
    float m_ClearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    bool m_VSync = true;
    bool m_FrameActive = false;
    bool m_FrameSubmitted = false;
    bool m_EntityPickingPassActive = false;
    bool m_OffscreenSequenceActive = false;
    // FatalError後は部分的なCommand記録/同期状態を再利用せずShutdownします。
    bool m_FatalError = false;
    bool m_GraphicsPipelineBound = false;
    Ref<RHIOffscreenRenderTarget> m_ActiveOffscreenRenderTarget;
};
} // namespace Raven
