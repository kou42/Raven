#pragma once

#include "Raven/Renderer/RHI/ISceneRuntime.h"

#include "Raven/Assets/RHIShaderAsset.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHIScenePipelineCache.h"
#include "Raven/Platform/Vulkan/VulkanSceneContext.h"
#include "Raven/UI/Rendering/ExplicitUIRenderer.h"
#include "Raven/UI/Core/UIDrawList.h"

#include <vector>
#include <unordered_map>

namespace Raven
{

class Mesh;
class Scene;
class RHIDevice;
class VulkanSceneRHIDevice;

// 通常Renderer QueueをVulkan Explicit Sceneへ流すためのRuntime所有境界です。
// Context / Device / Shader Asset / Pipeline / 既定Textureの終了順序を一か所で管理します。
class VulkanSceneRuntime final : public ISceneRuntime
{
public:
    VulkanSceneRuntime();
    ~VulkanSceneRuntime();

    VulkanSceneRuntime(const VulkanSceneRuntime&) = delete;
    VulkanSceneRuntime& operator=(const VulkanSceneRuntime&) = delete;

    bool Init(
        Window& window,
        const PipelineSpecification& pipelineSpecification,
        const RHIShaderAssetSpecification& vertexShader,
        const RHIShaderAssetSpecification& fragmentShader) override;

    // Frame開始前に通常MeshのExplicit RHI BufferをこのRuntimeのDeviceで構築し直します。
    // Context再生成後も古いDeviceのBufferを再利用しないため、呼び出し側は登録時に一度実行します。
    bool PrepareMesh(const Ref<Mesh>& mesh);

    // SceneのEntityが共有するMeshをFrame開始前に一括準備します。
    bool PrepareScene(Scene& scene) override;
    bool SupportsSceneFrameCapture() const override;
    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override;
    bool CaptureMainSceneFrame() override;
    bool CaptureOffscreenSceneFrame(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID) override;
    bool CreateAuxiliaryUIWindow(Window& window) override;
    void DestroyAuxiliaryUIWindow(Window& window) override;
    RHIFrameResult RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList) override;
    void SubmitUIFrame(const UIDrawList& drawList,
        uint32_t viewportWidth, uint32_t viewportHeight, const math::Vec2& logicalSize = {}) override;

    // Renderer::BeginScene()以降に蓄積された通常Queueを消費し、
    // Texture準備からPresentまでを一つのExplicit Frameとして実行します。
    // Descriptor準備はBeginFrameより前に行い、準備済みSnapshotをRuntime外へ渡しません。
    bool PrepareFrame() override;
    Ref<RHIComputeCommandEncoder> CreateComputeCommandEncoder() override;
    void DiscardPreparedFrame() override;
    // Application等がBeginFrame済みの場合にのみ呼び出します。End/Presentまで担当します。
    RHIFrameResult DrawPreparedFrame() override;

    // SwapChain再生成後にRender Target依存Pipelineも作り直します。
    bool Resize(uint32_t width, uint32_t height) override;

    void Shutdown() override;

    bool IsInitialized() const override;
    // Runtimeが所有するScene Frame境界を借用します。Window/Contextの所有権は移しません。
    // ApplicationへFrame管理を統合する際の共通入口です。Init成功後だけ使用してください。
    RHISceneFrameLifecycle* GetFrameLifecycle() override;
    RHIDevice* GetDevice();
    const Ref<RHITexture>& GetDefaultTexture() const;
    uint32_t GetWidth() const override;
    uint32_t GetHeight() const override;

private:
    struct AuxiliaryUIWindow;
    bool ResizeAuxiliaryUIWindow(AuxiliaryUIWindow& state, uint32_t width, uint32_t height);
    // WindowはWindowManager所有。GPU資源はClose CleanupでNative Windowより先に解放します。
    std::unordered_map<Window*, Scope<AuxiliaryUIWindow>> m_AuxiliaryWindows;
    struct PreparedOffscreenSceneFrame
    {
        Ref<RHIOffscreenRenderTarget> RenderTarget;
        Renderer::PreparedRHISceneFrame SceneFrame;
        uint32_t SelectedEntityID = 0u;
    };

    bool PrepareCurrentSceneFrame(Renderer::PreparedRHISceneFrame& outFrame);
    bool DrawPreparedOffscreenSceneFrame(
        RHISceneCommandList& commands,
        const PreparedOffscreenSceneFrame& prepared);
    bool CreatePipelines();
    bool HasMaterialShaders() const;
    bool CreateDefaultTexture();

private:
    Window* m_Window = nullptr;
    VulkanSceneContext m_Context;
    Scope<VulkanSceneRHIDevice> m_Device;
    RHIShaderAssetManager m_ShaderAssets;
    Ref<RHIShaderAsset> m_VertexShader;
    Ref<RHIShaderAsset> m_FragmentShader;
    Ref<RHIShaderAsset> m_PickingFragmentShader;
    Ref<RHIShaderAsset> m_OutlineFragmentShader;
    // Directional Lit/Masked用です。
    Ref<RHIShaderAsset> m_MaterialVertexShader;
    Ref<RHIShaderAsset> m_MaterialFragmentShader;
    Ref<RHIShaderAsset> m_MaterialPickingFragmentShader;
    Ref<RHIShaderAsset> m_MaterialOutlineFragmentShader;
    PipelineSpecification m_PipelineSpecification;
    std::string m_PipelineDebugName;
    Ref<RHIGraphicsPipeline> m_OpaquePipeline;
    Ref<RHIGraphicsPipeline> m_TransparentPipeline;
    RHIDebugLinePipelines m_DebugLinePipelines;
    Ref<RHIGraphicsPipeline> m_PickingPipeline;
    Ref<RHIGraphicsPipeline> m_OutlinePipeline;
    RHIMaterialPipelines m_MaterialPipelines;
    // MaterialごとのDepth/Cull等に合わせたPipelineです。Attachment形式に依存するためResizeで作り直します。
    RHIScenePipelineCache m_ScenePipelines;
    Ref<RHIGraphicsPipeline> m_MaterialPickingPipeline;
    Ref<RHIGraphicsPipeline> m_MaterialOutlinePipeline;
    Ref<RHIShaderAsset> m_UIVertexShader;
    Ref<RHIShaderAsset> m_UIFragmentShader;
    Ref<RHIGraphicsPipeline> m_UIPipeline;
    ExplicitUIRenderer m_UIRenderer;
    UIDrawList m_PendingUIDrawList;
    math::Vec2 m_PendingUILogicalSize{1.0f, 1.0f};
    uint32_t m_PendingUIWidth = 0u;
    uint32_t m_PendingUIHeight = 0u;
    Ref<RHITexture> m_DefaultTexture;
    Scope<Renderer::PreparedRHISceneFrame> m_PreparedFrame;
    std::vector<PreparedOffscreenSceneFrame> m_PreparedOffscreenFrames;
    PreparedExplicitUI m_PreparedUI;
    bool m_Initialized = false;
};

} // namespace Raven
