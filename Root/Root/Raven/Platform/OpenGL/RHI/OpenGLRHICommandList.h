#pragma once

#include "Raven/Platform/OpenGL/OpenGLOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHICommandList.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

#include <string_view>
#include <unordered_map>

namespace Raven
{

class OpenGLRHICommandList final : public RHICommandList
{
public:
    ~OpenGLRHICommandList() override = default;

    void Init() override;
    void BindDefaultRenderTarget() override;
    void BindRenderTarget(const Framebuffer& framebuffer) override;
    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4]) override;
    bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget) override;
    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override;
    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override;
    RHIRenderTargetState CaptureRenderTargetState() const override;
    void RestoreRenderTargetState(const RHIRenderTargetState& state) override;
    void SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    RHIViewport GetViewport() const override;
    void SetScissor(bool enabled, int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    RHIScissor GetScissor() const override;
    RHIOverlayRasterState CaptureOverlayRasterState() const override;
    void RestoreOverlayRasterState(const RHIOverlayRasterState& state) override;
    RHIOverlayBindingState CaptureOverlayBindingState() const override;
    void RestoreOverlayBindingState(const RHIOverlayBindingState& state) override;
    void SetClearColor(float r, float g, float b, float a) override;
    void Clear() override;

    void BindPipeline(const Ref<Pipeline>& pipeline) override;
    void BindTexture(const std::string& name, const Ref<Texture>& texture, uint32_t slot) override;
    void UploadUniform(const std::string& name, const UniformValue& value) override;
    void DrawIndexed(const Ref<VertexArray>& vertexArray, uint32_t indexCount = 0, uint32_t firstIndex = 0) override;

    bool IsOffscreenRenderTargetActive() const override;
    // 共通Scene命令も同じ描画先へ記録できるよう、Passの状態を共有します。
    const Ref<OpenGLOffscreenPass>& GetOffscreenPass() const { return m_OffscreenPass; }

private:
    // DrawIndexedのPrimitiveTopologyとTexture / UniformのShader解決に使用します。
    // OpenGLはImmediate APIですが、Explicit APIのCommandListと同様に現在の描画stateを保持します。
    Ref<Pipeline> m_CurrentPipeline;
    Ref<OpenGLOffscreenPass> m_OffscreenPass = CreateRef<OpenGLOffscreenPass>();
};

class OpenGLRHIDevice;

// Default Targetと共通off-screen Targetへの共通Scene命令。
// Legacy CommandListとは、描画先を表すoff-screen Pass以外の状態追跡を共有しません。
class OpenGLSceneCommandList final : public RHISceneCommandList
{
public:
    // offscreenPassを渡すと、Legacy CommandListが開始したPassの内側へ記録できます。
    OpenGLSceneCommandList(OpenGLSceneFrameLifecycle& frame, OpenGLRHIDevice& device,
        Ref<OpenGLOffscreenPass> offscreenPass = nullptr);
    OpenGLSceneCommandList(const OpenGLSceneCommandList&) = delete;
    OpenGLSceneCommandList& operator=(const OpenGLSceneCommandList&) = delete;

    // 現在のContextと描画先へ記録を開始できるかを調べます。Frameは破棄しません。
    // Legacy描画が残したGLエラーは、このCommandListの失敗と混同しないよう報告して取り除きます。
    bool CanBeginRecording() const;

    bool SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    bool DisableScissor() override;
    bool ClearColor(const float color[4]) override;
    bool BindPipeline(const Ref<RHIGraphicsPipeline>& pipeline) override;
    bool BindMaterial(const RHIMaterialProperties& material) override;
    bool SetNormalTransform(const std::array<float,
        RHISceneMaterialConstants::NormalTransformFloatCount>& transform) override;
    bool SetClipTransform(const std::array<float, 16>& transform) override;
    bool DrawIndexed(const Ref<RHIBuffer>& vertexBuffer, const Ref<RHIBuffer>& indexBuffer,
        uint32_t indexCount, uint32_t firstIndex = 0) override;

    bool BindScreenPass(const Ref<RHITexture>& first, const Ref<RHITexture>& second,
        const RHIScreenPassConstants& constants) override;
    bool Draw(uint32_t vertexCount) override;
    bool BeginOffscreenSequence() override;
    bool EndOffscreenSequence() override;
    bool MeasureGpuTime(const std::function<bool(RHISceneCommandList&)>& work,
        Ref<RHIComputeTimestamp>& timestamp) override;

    bool SetEntityID(int32_t entityID) override;
    bool BeginOffscreenRenderTarget(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, const float clearColor[4]) override;
    bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>& renderTarget) override;
    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override;
    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const RHIEntityPickingRequest& request) override;

private:
    bool PrepareRecording();
    bool CheckNativeResult();
    bool Fail();
    bool HasBoundProgram() const;
    bool UsesScreenPass() const;
    // PipelineのBinding契約が求める値を、すべて設定済みかを返します。
    bool AreDrawInputsReady() const;
    bool IsExpectedFramebufferBound() const;
    // Program内に存在するUniformだけを更新します。値の意味に必要なUniformは呼び出し側で検証します。
    void UploadMaterialUniforms(const RHIMaterialProperties& material);
    int32_t GetUniformLocation(const char* pName);
    void ApplyScissor(const RHIScenePixelRect& rect);
    // 現在の描画先全体です。off-screen Pass中はTarget、それ以外はWindowの実Pixel寸法を返します。
    RHIScenePixelRect GetActiveRenderRect() const;
    // 描画先が変わると、直前のPipelineとの互換性は保証されません。再Bindを必須にします。
    void ResetPipeline();

    OpenGLSceneFrameLifecycle& m_Frame;
    OpenGLRHIDevice& m_Device;
    uint64_t m_Serial = 0;
    uint32_t m_VertexArray = 0;
    uint32_t m_Program = 0;
    // 同じProgramで続けて描く間だけ有効です。名前は文字列リテラルのため、参照先は失効しません。
    std::unordered_map<std::string_view, int32_t> m_UniformLocations;
    Ref<RHIGraphicsPipeline> m_Pipeline;
    std::vector<uint32_t> m_EnabledLocations;
    bool m_MaterialReady = false;
    bool m_TransformReady = false;
    // Directional LitではWorld Normal行列を設定するまでDrawを拒否します。
    bool m_NormalReady = false;
    // Picking Passでは、Drawごとに整数値を設定するまでDrawを拒否します。
    bool m_EntityReady = false;
    bool m_ScreenPassReady = false;
    // Frameの終了処理がCommandListより後に実行されても参照できるよう共有所有します。
    Ref<OpenGLOffscreenPass> m_OffscreenPass;
};

} // namespace Raven
