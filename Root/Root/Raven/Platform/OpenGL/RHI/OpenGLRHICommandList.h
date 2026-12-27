#pragma once

#include "Raven/Renderer/RHI/RHICommandList.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"

namespace Raven
{

class OpenGLRHICommandList final : public RHICommandList
{
public:
    ~OpenGLRHICommandList() override = default;

    void Init() override;
    void BindDefaultRenderTarget() override;
    void BindRenderTarget(const Framebuffer& framebuffer) override;
    RHIRenderTargetState CaptureRenderTargetState() const override;
    void RestoreRenderTargetState(const RHIRenderTargetState& state) override;
    void SetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    RHIViewport GetViewport() const override;
    void SetScissor(bool enabled, int32_t x, int32_t y, uint32_t width, uint32_t height) override;
    RHIScissor GetScissor() const override;
    RHIOverlayRasterState CaptureOverlayRasterState() const override;
    void SetOverlayRasterState() override;
    void RestoreOverlayRasterState(const RHIOverlayRasterState& state) override;
    RHIOverlayBindingState CaptureOverlayBindingState() const override;
    void RestoreOverlayBindingState(const RHIOverlayBindingState& state) override;
    void SetClearColor(float r, float g, float b, float a) override;
    void Clear() override;

    void BindPipeline(const Ref<Pipeline>& pipeline) override;
    void RestorePipelineBinding(const Ref<Pipeline>& pipeline) override;
    void BindTexture(const std::string& name, const Ref<Texture>& texture, uint32_t slot) override;
    void UploadUniform(const std::string& name, const UniformValue& value) override;
    void DrawIndexed(const Ref<VertexArray>& vertexArray, uint32_t indexCount = 0, uint32_t firstIndex = 0) override;

private:
    // DrawIndexedのPrimitiveTopologyとTexture / UniformのShader解決に使用します。
    // OpenGLはImmediate APIですが、Explicit APIのCommandListと同様に現在の描画stateを保持します。
    Ref<Pipeline> m_CurrentPipeline;
};

class OpenGLRHIDevice;

// Default Target専用の共通Scene命令。既存Legacy CommandListとは状態追跡を共有しません。
class OpenGLSceneCommandList final : public RHISceneCommandList
{
public:
    OpenGLSceneCommandList(OpenGLSceneFrameLifecycle& frame, OpenGLRHIDevice& device);
    OpenGLSceneCommandList(const OpenGLSceneCommandList&) = delete;
    OpenGLSceneCommandList& operator=(const OpenGLSceneCommandList&) = delete;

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

    bool SetEntityID(int32_t) override { return Fail(); }
    bool BeginOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>&, const float[4]) override { return Fail(); }
    bool EndOffscreenRenderTarget(const Ref<RHIOffscreenRenderTarget>&) override { return Fail(); }
    bool BeginEntityPickingPass(const Ref<RHIOffscreenRenderTarget>&, const RHIEntityPickingRequest&) override { return Fail(); }
    bool EndEntityPickingPass(const Ref<RHIOffscreenRenderTarget>&, const RHIEntityPickingRequest&) override { return Fail(); }

private:
    bool PrepareRecording();
    bool CheckNativeResult();
    bool Fail();
    bool HasBoundProgram() const;
    // Program内に存在するUniformだけを更新します。値の意味に必要なUniformは呼び出し側で検証します。
    void UploadMaterialUniforms(const RHIMaterialProperties& material);
    void ApplyScissor(const RHIScenePixelRect& rect);

    OpenGLSceneFrameLifecycle& m_Frame;
    OpenGLRHIDevice& m_Device;
    uint64_t m_Serial = 0;
    uint32_t m_VertexArray = 0;
    uint32_t m_Program = 0;
    Ref<RHIGraphicsPipeline> m_Pipeline;
    std::vector<uint32_t> m_EnabledLocations;
    bool m_MaterialReady = false;
    bool m_TransformReady = false;
    // Directional LitではWorld Normal行列を設定するまでDrawを拒否します。
    bool m_NormalReady = false;
};

} // namespace Raven
