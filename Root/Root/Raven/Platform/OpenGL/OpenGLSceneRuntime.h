#pragma once

#include "Raven/Renderer/RHI/ISceneRuntime.h"

#include <unordered_map>

namespace Raven
{

class OpenGLFrameTimer;
class OpenGLSceneFrameLifecycle;

// OpenGLのDevice・Frame境界・補助Windowの描画を、DX12/Vulkanと同じRuntime契約で管理します。
// 描画命令は更新中に発行されるため、Frameは更新前に開始し、更新後はEnd/Presentだけを行います。
// Deviceの実体はRenderCommandが1つだけ保持し、このRuntimeが生成と解放の時点を決めます。
class OpenGLSceneRuntime final : public ISceneRuntime
{
public:
    OpenGLSceneRuntime();
    ~OpenGLSceneRuntime() override;

    OpenGLSceneRuntime(const OpenGLSceneRuntime&) = delete;
    OpenGLSceneRuntime& operator=(const OpenGLSceneRuntime&) = delete;

    // OpenGLのPipelineとShaderはMaterialと描画側が選ぶため、指定値は使用しません。
    bool Init(Window& window,
        const PipelineSpecification& pipelineSpecification,
        const RHIShaderAssetSpecification& vertexShader,
        const RHIShaderAssetSpecification& fragmentShader) override;

    // FatalError後はnullptrを返し、Shutdownして再Initするまで同じFrame境界を使わせません。
    RHISceneFrameLifecycle* GetFrameLifecycle() override;
    // OpenGLのMesh Bufferは最初の描画時に生成します。
    bool PrepareScene(Scene& scene) override;
    bool SupportsSceneFrameCapture() const override { return m_Initialized; }
    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override;
    bool CaptureMainSceneFrame() override { return m_Initialized; }
    bool BeginOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget) override;
    void DiscardOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget) override;
    bool CaptureOffscreenSceneFrame(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID = 0u) override;
    Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder() override;

    bool CreateAuxiliaryUIWindow(Window& window) override;
    void DestroyAuxiliaryUIWindow(Window& window) override;
    RHIFrameResult RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList) override;

    bool RecordsDuringUpdate() const override { return true; }
    RHIFrameResult BeginUpdate() override;
    // Main WindowのUIはUIContext::EndFrame内のUIRendererが記録済みです。
    void SubmitUIFrame(const UIDrawList& drawList,
        uint32_t viewportWidth, uint32_t viewportHeight, const math::Vec2& logicalSize = {}) override;
    bool PrepareFrame() override;
    RHIFrameResult DrawPreparedFrame() override;
    void DiscardPreparedFrame() override;
    bool Resize(uint32_t width, uint32_t height) override;

    uint32_t GetWidth() const override;
    uint32_t GetHeight() const override;
    bool IsInitialized() const override { return m_Initialized; }
    void Shutdown() override;

private:
    struct AuxiliaryUIWindow;
    RHIFrameResult RecordFatal(RHIFrameResult result);
    void ReleaseAuxiliaryUIWindow(Window& window, Scope<AuxiliaryUIWindow>& state);

    Window* m_pWindow = nullptr;
    Scope<OpenGLSceneFrameLifecycle> m_Frame;
    Scope<OpenGLFrameTimer> m_FrameTimer;
    // WindowはWindowManager所有です。Close Cleanupで、Native Windowより先に解放します。
    std::unordered_map<Window*, Scope<AuxiliaryUIWindow>> m_AuxiliaryWindows;
    bool m_Initialized = false;
    bool m_FatalError = false;
};

} // namespace Raven
