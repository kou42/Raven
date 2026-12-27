#pragma once

#include "Raven/Renderer/RHI/IExplicitSceneRuntime.h"

#include "DX12SceneCommandList.h"
#include "DX12SceneRHIDevice.h"

#include "Raven/Assets/RHIShaderAsset.h"
#include "Raven/Core/Window.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHISceneDrawItemBuilder.h"
#include "Raven/Renderer/RHI/RHIScenePipelineCache.h"
#include "Raven/Scene/Scene.h"
#include "Raven/UI/Rendering/ExplicitUIRenderer.h"
#include "Raven/UI/Core/UIDrawList.h"

#include <array>
#include <filesystem>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace Raven
{

// VulkanSceneRuntimeと同じ共通Renderer QueueをDX12 Sceneへ流すRuntimeです。
// native Resourceの生成・破棄はContext/Deviceに閉じ込めます。
class DX12SceneRuntime final : public IExplicitSceneRuntime
{
public:
    DX12SceneRuntime() = default;
    ~DX12SceneRuntime() { Shutdown(); }

    DX12SceneRuntime(const DX12SceneRuntime&) = delete;
    DX12SceneRuntime& operator=(const DX12SceneRuntime&) = delete;

    bool Init(Window& window,
        const PipelineSpecification& pipelineSpecification,
        const RHIShaderAssetSpecification& vertexShader,
        const RHIShaderAssetSpecification& fragmentShader) override
    {
        Shutdown();
        if (window.GetBackend() != RHIBackend::DirectX12 ||
            pipelineSpecification.Topology != PrimitiveTopology::Triangles)
        {
            return false;
        }
        if (m_Context.Init(window) == false)
        {
            // 部分初期化されたDevice/SwapChainを次回Initへ持ち越しません。
            Shutdown();
            return false;
        }
        m_Window = &window;

        m_Device = CreateScope<DX12SceneRHIDevice>(m_Context);
        m_PipelineDebugName = pipelineSpecification.DebugName != nullptr ?
            pipelineSpecification.DebugName : "Unnamed Pipeline";
        m_PipelineSpecification = pipelineSpecification;
        m_PipelineSpecification.DebugName = m_PipelineDebugName.c_str();
        m_VertexShader = m_ShaderAssets.Load(vertexShader, RHIBackend::DirectX12);
        m_FragmentShader = m_ShaderAssets.Load(fragmentShader, RHIBackend::DirectX12);
        RHIShaderAssetSpecification pickingFragment{};
        pickingFragment.DirectX12Path =
            "Raven/Assets/Shaders/DirectX12/SceneMesh.picking.ps.dxil";
        pickingFragment.EntryPoint = "PickingPSMain";
        m_PickingFragmentShader =
            m_ShaderAssets.Load(pickingFragment, RHIBackend::DirectX12);
        RHIShaderAssetSpecification outlineFragment{};
        outlineFragment.DirectX12Path = "Raven/Assets/Shaders/DirectX12/SceneMesh.outline.ps.dxil";
        outlineFragment.EntryPoint = "OutlinePSMain";
        m_OutlineFragmentShader = m_ShaderAssets.Load(outlineFragment, RHIBackend::DirectX12);
        RHIShaderAssetSpecification uiVertex{};
        uiVertex.DirectX12Path = "Raven/Assets/Shaders/DirectX12/UI.vs.dxil";
        uiVertex.EntryPoint = "VSMain";
        RHIShaderAssetSpecification uiFragment{};
        uiFragment.DirectX12Path = "Raven/Assets/Shaders/DirectX12/UI.ps.dxil";
        uiFragment.EntryPoint = "PSMain";
        m_UIVertexShader = m_ShaderAssets.Load(uiVertex, RHIBackend::DirectX12);
        m_UIFragmentShader = m_ShaderAssets.Load(uiFragment, RHIBackend::DirectX12);
        if (m_VertexShader == nullptr || m_FragmentShader == nullptr ||
            m_PickingFragmentShader == nullptr || m_OutlineFragmentShader == nullptr ||
            m_UIVertexShader == nullptr || m_UIFragmentShader == nullptr)
        {
            // Shader Assetは相対Pathで開くため、Visual Studioの作業Directoryも表示します。
            std::cerr << "[DX12 Scene] Shader load failed. Working directory: "
                << std::filesystem::current_path().string() << "\n"
                << "  VS: " << vertexShader.DirectX12Path << "\n"
                << "  PS: " << fragmentShader.DirectX12Path << "\n";
            Shutdown();
            return false;
        }
        // Directional Lit/Masked用Shaderです。欠落してもUnlit SceneとUIは継続し、
        // 該当MaterialのDrawはPipeline解決時に診断付きで失敗します。
        const auto loadMaterialShader = [this](const char* path, const char* entryPoint)
        {
            RHIShaderAssetSpecification shader{};
            shader.DirectX12Path = path;
            shader.EntryPoint = entryPoint;
            return m_ShaderAssets.Load(shader, RHIBackend::DirectX12);
        };
        m_MaterialVertexShader = loadMaterialShader(
            "Raven/Assets/Shaders/DirectX12/SceneMaterial.vs.dxil", "VSMain");
        m_MaterialFragmentShader = loadMaterialShader(
            "Raven/Assets/Shaders/DirectX12/SceneMaterial.ps.dxil", "PSMain");
        m_MaterialPickingFragmentShader = loadMaterialShader(
            "Raven/Assets/Shaders/DirectX12/SceneMaterial.picking.ps.dxil", "PickingPSMain");
        m_MaterialOutlineFragmentShader = loadMaterialShader(
            "Raven/Assets/Shaders/DirectX12/SceneMaterial.outline.ps.dxil", "OutlinePSMain");
        if (HasMaterialShaders() == false)
        {
            std::cerr << "[DX12 Scene] Masked/Directional Lit shaders are unavailable.\n";
        }
        if (CreatePipelines() == false)
        {
            std::cerr << "[DX12 Scene] Graphics Pipeline creation failed.\n";
            Shutdown();
            return false;
        }
        if (CreateDefaultTexture() == false)
        {
            std::cerr << "[DX12 Scene] Default white texture creation failed.\n";
            Shutdown();
            return false;
        }
        m_Initialized = true;
        return true;
    }

    bool PrepareMesh(const Ref<Mesh>& mesh)
    {
        if (m_Initialized == false || m_Device == nullptr ||
            mesh == nullptr || m_Context.GetActiveCommandList() != nullptr)
        {
            return false;
        }
        // 別Deviceで生成したBufferを誤用しないよう、このRuntimeで再構築します。
        return mesh->PrepareResources(*m_Device);
    }

    bool PrepareScene(Scene& scene) override
    {
        if (m_Initialized == false || m_Device == nullptr)
        {
            return false;
        }
        // Vulkan側と同じScene入口で共有Meshを1回ずつ準備します。
        // DX12のDraw Commandが揃うまでは描画自体は呼び出し側で行いません。
        if (m_Context.GetNativeDevice() == nullptr ||
            m_Context.GetActiveCommandList() != nullptr)
        {
            return false;
        }
        return scene.PrepareRHIMeshes(*m_Device);
    }

    bool SupportsOffscreenSceneRendering() const override;
    Ref<RHIOffscreenRenderTarget> CreateOffscreenRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification) override;
    bool CaptureMainSceneFrame() override;
    bool CaptureOffscreenSceneFrame(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID) override;
    bool CreateAuxiliaryUIWindow(Window& window) override;
    void DestroyAuxiliaryUIWindow(Window& window) override;
    RHIFrameResult RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList) override;

    void SubmitUIFrame(const UIDrawList& drawList,
        uint32_t viewportWidth, uint32_t viewportHeight, const math::Vec2& logicalSize = {}) override
    {
        m_PendingUIDrawList = drawList;
        m_PendingUIWidth = viewportWidth;
        m_PendingUIHeight = viewportHeight;
        m_PendingUILogicalSize = logicalSize.x == 0.0f && logicalSize.y == 0.0f
            ? math::Vec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)) : logicalSize;
    }

    // Descriptor準備をBeginFrameより前に行い、Contextと同じRuntimeがSnapshotを保持します。
    void DiscardPreparedFrame() override
    {
        // Acquire失敗時の準備済みResourceを再生成・終了前に解放します。
        m_PreparedFrame.reset();
        m_PreparedOffscreenFrames.clear();
        m_PreparedUI = {};
    }

    bool PrepareFrame() override
    {
        m_PreparedUI = {};
        if (m_Initialized == false || m_Device == nullptr ||
            m_OpaquePipeline == nullptr || m_TransparentPipeline == nullptr ||
            m_DebugLinePipelines.IsValid() == false || m_UIPipeline == nullptr ||
            m_PickingPipeline == nullptr ||
            m_DefaultTexture == nullptr ||
            m_Context.GetActiveCommandList() != nullptr)
        {
            return false;
        }
        if (m_PreparedFrame == nullptr)
        {
            auto prepared = CreateScope<Renderer::PreparedRHISceneFrame>();
            if (PrepareCurrentSceneFrame(*prepared) == false)
            {
                return false;
            }
            m_PreparedFrame = std::move(prepared);
        }
        if (m_UIRenderer.Prepare(*m_Device, m_PendingUIDrawList,
            m_PendingUILogicalSize, m_PendingUIWidth, m_PendingUIHeight,
            m_DefaultTexture, m_UIPipeline, m_PreparedUI) == false)
        {
            return false;
        }
        return true;
    }

    // Application等がBeginFrameを呼び出した後に使用します。二重Acquireは行いません。
    RHIFrameResult DrawPreparedFrame() override
    {
        if (m_Initialized == false || m_PreparedFrame == nullptr ||
            m_Context.GetActiveCommandList() == nullptr)
        {
            return RHIFrameResult::FatalError;
        }
        DX12SceneCommandList commands(m_Context);
        const RHIFrameResult result = Renderer::DrawPreparedRHISceneFrame(
            m_Context, commands, *m_PreparedFrame,
            [this](RHISceneCommandList& uiCommands)
            {
                for (const PreparedOffscreenSceneFrame& prepared :
                    m_PreparedOffscreenFrames)
                {
                    if (DrawPreparedOffscreenSceneFrame(
                        uiCommands, prepared) == false)
                    {
                        return false;
                    }
                }
                return m_UIRenderer.Draw(uiCommands, m_UIPipeline, m_PreparedUI);
            });
        // GPU使用中のResourceはContext側のFrameResourceがFence完了まで保持します。
        m_PreparedFrame.reset();
        m_PreparedOffscreenFrames.clear();
        m_PreparedUI = {};
        // FatalErrorでもDevice破棄は所有元Applicationの終了処理に委譲します。
        return result;
    }

    RHIFrameResult DrawFrame()
    {
        if (PrepareFrame() == false)
        {
            return RHIFrameResult::FatalError;
        }
        const RHIFrameResult begin = m_Context.BeginFrame();
        if (begin != RHIFrameResult::Success)
        {
            m_PreparedFrame.reset();
            return begin;
        }
        return DrawPreparedFrame();
    }

    bool Resize(uint32_t width, uint32_t height) override
    {
        if (m_Initialized == false || width == 0 || height == 0)
        {
            return false;
        }
        // 旧Frame参照を外してからContext/SwapChainを再生成します。
        m_PreparedFrame.reset();
        m_PreparedOffscreenFrames.clear();
        m_PreparedUI = {};
        if (m_Context.Resize(width, height) == false)
        {
            return false;
        }
        // Depth/RTV再生成後、Attachment形式に合うPSOを作り直します。
        m_OpaquePipeline.reset();
        m_TransparentPipeline.reset();
        m_DebugLinePipelines = {};
        m_PickingPipeline.reset();
        m_OutlinePipeline.reset();
        m_MaterialPipelines = {};
        m_ScenePipelines.Clear();
        m_MaterialPickingPipeline.reset();
        m_MaterialOutlinePipeline.reset();
        m_UIPipeline.reset();
        if (CreatePipelines() == false)
        {
            // 所有元ApplicationがScene→Renderer→Runtimeの順に終了します。
            return false;
        }
        return true;
    }

    void Shutdown() override
    {
        // Main Deviceを解放する前に、補助SwapChainのFence待機とFrame参照解放を完了します。
        m_AuxiliaryWindows.clear();
        m_PreparedFrame.reset();
        m_PreparedOffscreenFrames.clear();
        m_PreparedUI = {};
        // ContextのShutdownはQueueのFenceを待つため、参照を先に解放しても
        // FrameResourceが保持するGPU使用中Resourceは完了まで生存します。
        m_OpaquePipeline.reset();
        m_TransparentPipeline.reset();
        m_DebugLinePipelines = {};
        m_PickingPipeline.reset();
        m_OutlinePipeline.reset();
        m_MaterialPipelines = {};
        m_ScenePipelines.Clear();
        m_MaterialPickingPipeline.reset();
        m_MaterialOutlinePipeline.reset();
        m_UIPipeline.reset();
        m_UIVertexShader.reset();
        m_UIFragmentShader.reset();
        m_DefaultTexture.reset();
        m_VertexShader.reset();
        m_FragmentShader.reset();
        m_PickingFragmentShader.reset();
        m_OutlineFragmentShader.reset();
        m_MaterialVertexShader.reset();
        m_MaterialFragmentShader.reset();
        m_MaterialPickingFragmentShader.reset();
        m_MaterialOutlineFragmentShader.reset();
        m_ShaderAssets.Clear();
        m_Device.reset();
        m_Context.Shutdown();
        m_PipelineSpecification = {};
        m_PipelineDebugName.clear();
        m_Window = nullptr;
        m_Initialized = false;
    }

    bool IsInitialized() const override { return m_Initialized; }
    // Runtimeが所有するContextのFrame境界を公開します。Shutdown後は参照しないでください。
    RHISceneFrameLifecycle* GetFrameLifecycle() override
    {
        return m_Initialized == true ? &m_Context : nullptr;
    }
    RHIDevice* GetDevice()
    {
        return m_Initialized == true ? m_Device.get() : nullptr;
    }
    const Ref<RHITexture>& GetDefaultTexture() const { return m_DefaultTexture; }
    uint32_t GetWidth() const override
    {
        return m_Window != nullptr ? m_Window->GetFramebufferWidth() : 0;
    }
    uint32_t GetHeight() const override
    {
        return m_Window != nullptr ? m_Window->GetFramebufferHeight() : 0;
    }

private:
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

    static math::Mat4 DX12ClipCorrection()
    {
        // RavenのNDC Z[-1,1]をDX12の[0,1]へ変換します。
        // Vulkanと異なりViewportのY反転は行いません。
        return math::Mat4(
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 0.5f, 0.5f,
            0.0f, 0.0f, 0.0f, 1.0f);
    }

    bool CreatePipelines()
    {
        if (m_Device == nullptr || m_VertexShader == nullptr ||
            m_FragmentShader == nullptr ||
            m_VertexShader->IsValid() == false ||
            m_FragmentShader->IsValid() == false)
        {
            return false;
        }
        Ref<RHIGraphicsPipeline> opaque;
        Ref<RHIGraphicsPipeline> transparent;
        if (Renderer::CreateRHIScenePipelines(*m_Device,
            m_PipelineSpecification, m_VertexShader->GetBinary(),
            m_FragmentShader->GetBinary(), opaque, transparent) == false)
        {
            return false;
        }
        RHIDebugLinePipelines debugLine;
        if (Renderer::CreateRHIDebugLinePipelines(*m_Device,
            m_VertexShader->GetBinary(), m_FragmentShader->GetBinary(),
            debugLine) == false)
        {
            return false;
        }
        Ref<RHIGraphicsPipeline> pickingPipeline;
        if (m_PickingFragmentShader == nullptr ||
            m_PickingFragmentShader->IsValid() == false ||
            Renderer::CreateRHIEntityPickingPipeline(
                *m_Device, m_PipelineSpecification,
                m_VertexShader->GetBinary(),
                m_PickingFragmentShader->GetBinary(),
                pickingPipeline) == false)
        {
            return false;
        }
        Ref<RHIGraphicsPipeline> uiPipeline;
        if (ExplicitUIRenderer::CreatePipeline(
            *m_Device, m_UIVertexShader->GetBinary(),
            m_UIFragmentShader->GetBinary(), uiPipeline) == false)
        {
            return false;
        }
        Ref<RHIGraphicsPipeline> outline;
        if (m_OutlineFragmentShader == nullptr || m_OutlineFragmentShader->IsValid() == false ||
            Renderer::CreateRHISelectionOutlinePipeline(*m_Device, *opaque,
                m_OutlineFragmentShader->GetBinary(), outline) == false)
        {
            return false;
        }
        RHIMaterialPipelines materialPipelines;
        Ref<RHIGraphicsPipeline> materialPicking;
        Ref<RHIGraphicsPipeline> materialOutline;
        if (HasMaterialShaders() == true)
        {
            const RHIShaderBinary& materialVertex = m_MaterialVertexShader->GetBinary();
            const RHIShaderBinary& materialFragment = m_MaterialFragmentShader->GetBinary();
            if (Renderer::CreateRHIMaterialPipelines(*m_Device, m_PipelineSpecification,
                    materialVertex, materialFragment, materialVertex, materialFragment,
                    materialPipelines) == false ||
                Renderer::CreateRHIEntityPickingPipeline(*m_Device, m_PipelineSpecification,
                    materialVertex, m_MaterialPickingFragmentShader->GetBinary(),
                    materialPicking, true) == false ||
                Renderer::CreateRHISelectionOutlinePipeline(*m_Device, *materialPipelines.LitOpaque,
                    m_MaterialOutlineFragmentShader->GetBinary(), materialOutline) == false)
            {
                return false;
            }
        }
        RHISceneShaderSet sceneShaders;
        sceneShaders.Unlit = { m_VertexShader->GetBinary(), m_FragmentShader->GetBinary() };
        if (HasMaterialShaders() == true)
        {
            // 1つのShaderがMaskedとDirectional Litの両方を、Material定数で切り替えます。
            sceneShaders.UnlitMasked = { m_MaterialVertexShader->GetBinary(), m_MaterialFragmentShader->GetBinary() };
            sceneShaders.DirectionalLit = sceneShaders.UnlitMasked;
        }
        m_ScenePipelines.SetShaders(std::move(sceneShaders));
        m_MaterialPipelines = std::move(materialPipelines);
        m_MaterialPickingPipeline = std::move(materialPicking);
        m_MaterialOutlinePipeline = std::move(materialOutline);
        m_OutlinePipeline = std::move(outline);
        m_OpaquePipeline = std::move(opaque);
        m_TransparentPipeline = std::move(transparent);
        m_DebugLinePipelines = std::move(debugLine);
        m_PickingPipeline = std::move(pickingPipeline);
        m_UIPipeline = std::move(uiPipeline);
        return true;
    }

    bool HasMaterialShaders() const
    {
        return m_MaterialVertexShader != nullptr && m_MaterialFragmentShader != nullptr &&
            m_MaterialPickingFragmentShader != nullptr && m_MaterialOutlineFragmentShader != nullptr;
    }

    bool CreateDefaultTexture()
    {
        if (m_Device == nullptr)
        {
            return false;
        }
        RHITextureSpecification specification{};
        specification.Width = 1;
        specification.Height = 1;
        specification.Format = RHITextureFormat::RGBA8;
        specification.Usage = RHITextureUsage::Sampled;
        specification.GenerateMips = false;
        specification.DebugName = "DX12 Scene Default White";
        constexpr std::array<uint8_t, 4> white = {255u, 255u, 255u, 255u};
        m_DefaultTexture = m_Device->CreateTexture(
            specification, white.data(), white.size());
        return m_DefaultTexture != nullptr;
    }

    Window* m_Window = nullptr;
    DX12SceneContext m_Context;
    struct AuxiliaryUIWindow
    {
        // Renderer CacheはContextより先に破棄され、GPU使用中の参照はContextが保持します。
        DX12SceneContext Context;
        ExplicitUIRenderer Renderer;
        uint32_t Width = 0;
        uint32_t Height = 0;
    };
    // WindowはApplication/WindowManagerが所有し、Close Cleanupから登録解除します。
    std::unordered_map<Window*, Scope<AuxiliaryUIWindow>> m_AuxiliaryWindows;
    Scope<DX12SceneRHIDevice> m_Device;
    RHIShaderAssetManager m_ShaderAssets;
    Ref<RHIShaderAsset> m_VertexShader;
    Ref<RHIShaderAsset> m_FragmentShader;
    Ref<RHIShaderAsset> m_PickingFragmentShader;
    Ref<RHIShaderAsset> m_OutlineFragmentShader;
    // Directional Lit/Masked用です。SceneMaterial.hlslの4つのEntry Pointに対応します。
    Ref<RHIShaderAsset> m_MaterialVertexShader;
    Ref<RHIShaderAsset> m_MaterialFragmentShader;
    Ref<RHIShaderAsset> m_MaterialPickingFragmentShader;
    Ref<RHIShaderAsset> m_MaterialOutlineFragmentShader;
    PipelineSpecification m_PipelineSpecification{};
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
    PreparedExplicitUI m_PreparedUI;
    math::Vec2 m_PendingUILogicalSize{1.0f, 1.0f};
    uint32_t m_PendingUIWidth = 0u;
    uint32_t m_PendingUIHeight = 0u;
    Ref<RHITexture> m_DefaultTexture;
    Scope<Renderer::PreparedRHISceneFrame> m_PreparedFrame;
    std::vector<PreparedOffscreenSceneFrame> m_PreparedOffscreenFrames;
    bool m_Initialized = false;
};

} // namespace Raven
