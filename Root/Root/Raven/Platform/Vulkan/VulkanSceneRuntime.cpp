#include "VulkanSceneRuntime.h"

#include "VulkanSceneCommandList.h"
#include "VulkanSceneRHIDevice.h"

#include "Raven/Core/Window.h"
#include "Raven/Renderer/Mesh/Mesh.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneDrawItemBuilder.h"
#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"
#include "Raven/Scene/Scene.h"

#include <array>
#include <iostream>
#include <utility>

namespace Raven
{

struct VulkanSceneRuntime::AuxiliaryUIWindow
{
    // ContextはDevice/Queueを共有し、Window固有のRenderPass/Descriptor/Frameを所有します。
    // 依存するAdapter/Renderer/PipelineはContextより先に解放します。
    VulkanSceneContext Context;
    Scope<VulkanSceneRHIDevice> Device;
    ExplicitUIRenderer Renderer;
    Ref<RHIGraphicsPipeline> Pipeline;
    uint32_t Width = 0;
    uint32_t Height = 0;
};

bool VulkanSceneRuntime::CreateAuxiliaryUIWindow(Window& window)
{
    if (m_Initialized == false || &window == m_Window ||
        m_AuxiliaryWindows.find(&window) != m_AuxiliaryWindows.end())
    {
        return false;
    }
    auto state = CreateScope<AuxiliaryUIWindow>();
    if (state->Context.Init(window, &m_Context) == false)
    {
        return false;
    }
    state->Device = CreateScope<VulkanSceneRHIDevice>(state->Context);
    // SurfaceのColor FormatがMainと異なっても、そのWindowのRenderPass用PSOを生成します。
    if (ExplicitUIRenderer::CreatePipeline(*state->Device, m_UIVertexShader->GetBinary(),
        m_UIFragmentShader->GetBinary(), state->Pipeline) == false)
    {
        return false;
    }
    state->Width = window.GetFramebufferWidth();
    state->Height = window.GetFramebufferHeight();
    m_AuxiliaryWindows.emplace(&window, std::move(state));
    return true;
}

void VulkanSceneRuntime::DestroyAuxiliaryUIWindow(Window& window)
{
    // Context::Shutdownが共有DeviceのIdleを待ってからDescriptor/Frame/Surfaceを解放します。
    // MainのResourceはMain Context登録のままとし、補助Closeで無効化しません。
    m_AuxiliaryWindows.erase(&window);
}

bool VulkanSceneRuntime::ResizeAuxiliaryUIWindow(
    AuxiliaryUIWindow& state, uint32_t width, uint32_t height)
{
    if (state.Context.Resize(width, height) == false)
    {
        return false;
    }
    // Resizeが旧RenderPassとPSO/Descriptorを無効化するため、再Acquire前に作り直します。
    state.Pipeline.reset();
    if (ExplicitUIRenderer::CreatePipeline(*state.Device, m_UIVertexShader->GetBinary(),
        m_UIFragmentShader->GetBinary(), state.Pipeline) == false)
    {
        return false;
    }
    state.Width = width;
    state.Height = height;
    return true;
}

RHIFrameResult VulkanSceneRuntime::RenderAuxiliaryUIWindow(
    Window& window, const UIDrawList& drawList)
{
    const auto found = m_AuxiliaryWindows.find(&window);
    if (m_Initialized == false || found == m_AuxiliaryWindows.end() ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
    {
        return RHIFrameResult::FatalError;
    }
    const uint32_t width = window.GetFramebufferWidth();
    const uint32_t height = window.GetFramebufferHeight();
    if (width == 0 || height == 0 || window.GetState() == WindowState::Minimized)
    {
        return RHIFrameResult::ResizeRequired;
    }
    AuxiliaryUIWindow& state = *found->second;
    if ((state.Width != width || state.Height != height) &&
        ResizeAuxiliaryUIWindow(state, width, height) == false)
    {
        return RHIFrameResult::FatalError;
    }
    const VkExtent2D extent = state.Context.GetExtent();
    PreparedExplicitUI prepared;
    // DescriptorはWindow固有Contextに準備します。Mainと共有するViewport Textureは同じ
    // Graphics Queue上の既存Image Barrier（Color Write↔Fragment Read）で同期されます。
    if (state.Renderer.Prepare(*state.Device, drawList,
        math::Vec2(static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight())), extent.width, extent.height,
        m_DefaultTexture, state.Pipeline, prepared) == false)
    {
        return RHIFrameResult::FatalError;
    }
    const RHIFrameResult begin = state.Context.BeginFrame();
    if (begin == RHIFrameResult::ResizeRequired)
    {
        return ResizeAuxiliaryUIWindow(state, width, height) == true
            ? RHIFrameResult::ResizeRequired : RHIFrameResult::FatalError;
    }
    if (begin != RHIFrameResult::Success)
    {
        return RHIFrameResult::FatalError;
    }
    VulkanSceneCommandList target(state.Context);
    RHIStatisticsCommandList commands(target, RHIDrawScope::AuxiliaryWindow);
    if (state.Renderer.Draw(commands, state.Pipeline, prepared) == false)
    {
        // Mainと同じく、記録に失敗したFrameはSubmitもPresentもしません。
        state.Context.AbortFrame();
        return RHIFrameResult::FatalError;
    }
    const RHIFrameResult finished = RHISceneMeshRenderer::FinishActiveFrame(state.Context);
    if (finished == RHIFrameResult::FatalError)
    {
        return RHIFrameResult::FatalError;
    }
    if (finished == RHIFrameResult::ResizeRequired)
    {
        return ResizeAuxiliaryUIWindow(state, width, height) == true
            ? RHIFrameResult::ResizeRequired : RHIFrameResult::FatalError;
    }
    Renderer::RecordDraws(commands);
    return RHIFrameResult::Success;
}

// VulkanSceneRHIDeviceの完全型が見える実装側で特殊メンバーを定義し、
// header利用側がunique_ptrの破棄処理を生成しないようにします。
VulkanSceneRuntime::VulkanSceneRuntime() = default;

VulkanSceneRuntime::~VulkanSceneRuntime()
{
    Shutdown();
}

bool VulkanSceneRuntime::Init(
    Window& window,
    const PipelineSpecification& pipelineSpecification,
    const RHIShaderAssetSpecification& vertexShader,
    const RHIShaderAssetSpecification& fragmentShader)
{
    Shutdown();
    if (window.GetBackend() != RHIBackend::Vulkan ||
        pipelineSpecification.Topology == PrimitiveTopology::None)
    {
        return false;
    }

    m_Window = &window;
    if (m_Context.Init(window) == false)
    {
        Shutdown();
        return false;
    }

    m_Device = CreateScope<VulkanSceneRHIDevice>(m_Context);
    m_PipelineDebugName = pipelineSpecification.DebugName != nullptr ?
        pipelineSpecification.DebugName : "Unnamed Pipeline";
    m_PipelineSpecification = pipelineSpecification;
    m_PipelineSpecification.DebugName = m_PipelineDebugName.c_str();
    m_VertexShader = m_ShaderAssets.Load(vertexShader, RHIBackend::Vulkan);
    m_FragmentShader = m_ShaderAssets.Load(fragmentShader, RHIBackend::Vulkan);
    RHIShaderAssetSpecification pickingFragment{};
    pickingFragment.VulkanPath = "Raven/Assets/Shaders/Vulkan/EntityPicking.frag.spv";
    m_PickingFragmentShader = m_ShaderAssets.Load(pickingFragment, RHIBackend::Vulkan);
    RHIShaderAssetSpecification outlineFragment{};
    outlineFragment.VulkanPath = "Raven/Assets/Shaders/Vulkan/SelectionOutline.frag.spv";
    m_OutlineFragmentShader = m_ShaderAssets.Load(outlineFragment, RHIBackend::Vulkan);
    RHIShaderAssetSpecification uiVertex{};
    uiVertex.VulkanPath = "Raven/Assets/Shaders/Vulkan/UI.vert.spv";
    RHIShaderAssetSpecification uiFragment{};
    uiFragment.VulkanPath = "Raven/Assets/Shaders/Vulkan/UI.frag.spv";
    m_UIVertexShader = m_ShaderAssets.Load(uiVertex, RHIBackend::Vulkan);
    m_UIFragmentShader = m_ShaderAssets.Load(uiFragment, RHIBackend::Vulkan);
    // Directional Lit/Masked用Shaderです。欠落してもUnlit SceneとUIは継続し、
    // 該当MaterialのDrawはPipeline解決時に診断付きで失敗します。
    const auto loadMaterialShader = [this](const char* path)
    {
        RHIShaderAssetSpecification shader{};
        shader.VulkanPath = path;
        return m_ShaderAssets.Load(shader, RHIBackend::Vulkan);
    };
    m_MaterialVertexShader = loadMaterialShader(
        "Raven/Assets/Shaders/Vulkan/SceneMaterial.vert.spv");
    m_MaterialFragmentShader = loadMaterialShader(
        "Raven/Assets/Shaders/Vulkan/SceneMaterial.frag.spv");
    m_MaterialPickingFragmentShader = loadMaterialShader(
        "Raven/Assets/Shaders/Vulkan/SceneMaterialPicking.frag.spv");
    m_MaterialOutlineFragmentShader = loadMaterialShader(
        "Raven/Assets/Shaders/Vulkan/SceneMaterialOutline.frag.spv");
    if (HasMaterialShaders() == false)
    {
        std::cerr << "[Vulkan Scene] Masked/Directional Lit shaders are unavailable.\n";
    }
    if (m_VertexShader == nullptr || m_FragmentShader == nullptr ||
        m_UIVertexShader == nullptr || m_UIFragmentShader == nullptr ||
        m_PickingFragmentShader == nullptr || m_OutlineFragmentShader == nullptr ||
        CreatePipelines() == false ||
        CreateDefaultTexture() == false)
    {
        Shutdown();
        return false;
    }

    m_Initialized = true;
    return true;
}

bool VulkanSceneRuntime::PrepareMesh(const Ref<Mesh>& mesh)
{
    if (m_Initialized == false || m_Device == nullptr || mesh == nullptr ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
    {
        return false;
    }

    // Meshが別ContextのBufferを保持している可能性があるため、このDeviceで必ず再構築します。
    return mesh->PrepareResources(*m_Device);
}

bool VulkanSceneRuntime::PrepareScene(Scene& scene)
{
    if (m_Initialized == false || m_Device == nullptr ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
    {
        return false;
    }

    // Deviceの所有者はRuntimeです。SceneはBackendに依存せず、
    // 同じMeshを参照するEntityのGPU BufferをFrame前にまとめて構築します。
    return scene.PrepareRHIMeshes(*m_Device);
}

bool VulkanSceneRuntime::SupportsSceneFrameCapture() const
{
    return m_Initialized == true && m_Device != nullptr;
}

Ref<RHIOffscreenRenderTarget>
VulkanSceneRuntime::CreateOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (SupportsSceneFrameCapture() == false)
    {
        return nullptr;
    }
    return m_Device->CreateOffscreenRenderTarget(specification);
}

bool VulkanSceneRuntime::CaptureMainSceneFrame()
{
    if (SupportsSceneFrameCapture() == false ||
        m_PreparedFrame != nullptr ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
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

bool VulkanSceneRuntime::CaptureOffscreenSceneFrame(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID)
{
    if (SupportsSceneFrameCapture() == false ||
        renderTarget == nullptr || renderTarget->IsValid() == false ||
        m_PreparedFrame == nullptr ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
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

void VulkanSceneRuntime::SubmitUIFrame(
    const UIDrawList& drawList, uint32_t viewportWidth, uint32_t viewportHeight, const math::Vec2& logicalSize)
{
    m_PendingUIDrawList = drawList;
    m_PendingUIWidth = viewportWidth;
    m_PendingUIHeight = viewportHeight;
    m_PendingUILogicalSize = logicalSize.x == 0.0f && logicalSize.y == 0.0f
        ? math::Vec2(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)) : logicalSize;
}

void VulkanSceneRuntime::DiscardPreparedFrame()
{
    // Acquire失敗時に残った参照をSwapChain再生成やDevice破棄前に解放します。
    m_PreparedFrame.reset();
    m_PreparedOffscreenFrames.clear();
    m_PreparedUI = {};
}

Ref<RHIComputeCommandEncoder> VulkanSceneRuntime::CreateComputeCommandEncoder()
{
    return m_Initialized == true ? m_Device->CreateComputeCommandEncoder() : nullptr;
}

bool VulkanSceneRuntime::PrepareFrame()
{
    m_PreparedUI = {};
    if (m_Initialized == false || m_Device == nullptr ||
        m_OpaquePipeline == nullptr || m_TransparentPipeline == nullptr ||
        m_DebugLinePipelines.IsValid() == false || m_UIPipeline == nullptr ||
        m_PickingPipeline == nullptr ||
        m_DefaultTexture == nullptr ||
        m_Context.GetActiveCommandBuffer() != VK_NULL_HANDLE)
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
        std::cerr << "Vulkan UI frame preparation failed.\n";
        return false;
    }
    return true;
}

RHIFrameResult VulkanSceneRuntime::DrawPreparedFrame()
{
    if (m_Initialized == false || m_PreparedFrame == nullptr ||
        m_Context.GetActiveCommandBuffer() == VK_NULL_HANDLE)
    {
        return RHIFrameResult::FatalError;
    }
    VulkanSceneCommandList commands(m_Context);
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
    // GPUが参照するBufferはContext側がFence完了まで保持します。
    m_PreparedFrame.reset();
    m_PreparedOffscreenFrames.clear();
    m_PreparedUI = {};
    // FatalErrorでもRuntimeを破棄せず、所有元Applicationの終了処理へ委譲します。
    return result;
}

bool VulkanSceneRuntime::Resize(uint32_t width, uint32_t height)
{
    if (m_Initialized == false || width == 0 || height == 0)
    {
        return false;
    }

    // 再生成前に旧Frameの保持参照を外します。失敗時も所有元がShutdownします。
    m_PreparedFrame.reset();
    m_PreparedOffscreenFrames.clear();
    m_PreparedUI = {};
    if (m_Context.Resize(width, height) == false)
    {
        return false;
    }

    // Context::Resize()が旧RenderPass用native Pipelineを無効化しています。
    // 外部Refも破棄し、新しいRender Target情報から両Pipelineを再生成します。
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
        // Context/Deviceは維持し、Applicationに失敗を返して終了順序を守ります。
        return false;
    }
    return true;
}

void VulkanSceneRuntime::Shutdown()
{
    // 借用中のMain Textureを無効化する前に、補助のDescriptor/Submitを解放します。
    m_AuxiliaryWindows.clear();
    if (m_Context.GetDevice().IsValid() == true)
    {
        m_Context.GetDevice().WaitIdle();
    }

    // 準備済みFrameが保持する旧DeviceのBuffer参照を最初に解放します。
    m_PreparedFrame.reset();
    m_PreparedOffscreenFrames.clear();
    m_PreparedUI = {};
    // Contextより先に上位Resource参照を解放します。
    // Context自身も外部Refが残ったResourceをDevice破棄前に無効化します。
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
    m_PipelineSpecification = {};
    m_PipelineDebugName.clear();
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
    m_Window = nullptr;
    m_Initialized = false;
}

bool VulkanSceneRuntime::IsInitialized() const
{
    return m_Initialized;
}

RHISceneFrameLifecycle* VulkanSceneRuntime::GetFrameLifecycle()
{
    return m_Initialized == true ? &m_Context : nullptr;
}

RHIDevice* VulkanSceneRuntime::GetDevice()
{
    return m_Initialized == true ? m_Device.get() : nullptr;
}

const Ref<RHITexture>& VulkanSceneRuntime::GetDefaultTexture() const
{
    return m_DefaultTexture;
}

uint32_t VulkanSceneRuntime::GetWidth() const
{
    return m_Context.GetExtent().width;
}

uint32_t VulkanSceneRuntime::GetHeight() const
{
    return m_Context.GetExtent().height;
}

bool VulkanSceneRuntime::PrepareCurrentSceneFrame(
    Renderer::PreparedRHISceneFrame& outFrame)
{
    if (Renderer::PrepareRHISceneFrame(*m_Device, m_OpaquePipeline,
        m_TransparentPipeline, m_DefaultTexture,
        RHISceneDrawItemBuilder::VulkanClipCorrection(), outFrame, m_MaterialPipelines,
        &m_ScenePipelines) == false)
    {
        std::cerr << "Vulkan Scene frame preparation failed.\n";
        return false;
    }
    if (Renderer::PrepareRHIDebugLines(*m_Device, m_DefaultTexture,
        m_DebugLinePipelines, RHISceneDrawItemBuilder::VulkanClipCorrection(),
        outFrame.DebugLineItems) == false)
    {
        std::cerr << "Vulkan Debug Line preparation failed.\n";
        return false;
    }
    outFrame.DebugLinePipeline = m_DebugLinePipelines.Overlay;
    outFrame.Effects = Renderer::PrepareRHISceneEffects(*m_Device);
    return true;
}

bool VulkanSceneRuntime::DrawPreparedOffscreenSceneFrame(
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

    // 描画途中で失敗してもEndを試み、SwapChain RenderPassへ復帰させます。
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
        const bool beganPicking = commands.BeginEntityPickingPass(prepared.RenderTarget, pickingRequest);
        bool picked = false;
        bool endedPicking = false;
        if (beganPicking == true)
        {
            picked = RHISceneMeshRenderer::DrawEntityPicking(commands, m_PickingPipeline,
                prepared.SceneFrame.Items, m_MaterialPickingPipeline);
            // Draw失敗時もPassを閉じ、通常ColorをSampled Layoutへ戻す機会を残します。
            endedPicking = commands.EndEntityPickingPass(prepared.RenderTarget, pickingRequest);
        }
        drawn = beganPicking == true && picked == true && endedPicking == true;
    }

    const bool ended =
        commands.EndOffscreenRenderTarget(prepared.RenderTarget);
    return drawn == true && ended == true;
}

bool VulkanSceneRuntime::CreatePipelines()
{
    if (m_Device == nullptr ||
        m_VertexShader == nullptr || m_FragmentShader == nullptr ||
        m_VertexShader->IsValid() == false ||
        m_FragmentShader->IsValid() == false)
    {
        return false;
    }

    Ref<RHIGraphicsPipeline> opaque;
    Ref<RHIGraphicsPipeline> transparent;
    if (Renderer::CreateRHIScenePipelines(
        *m_Device,
        m_PipelineSpecification,
        m_VertexShader->GetBinary(),
        m_FragmentShader->GetBinary(),
        opaque,
        transparent) == false)
    {
        return false;
    }

    RHIDebugLinePipelines debugLine;
    if (Renderer::CreateRHIDebugLinePipelines(
        *m_Device, m_VertexShader->GetBinary(),
        m_FragmentShader->GetBinary(), debugLine) == false)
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

    Ref<RHIGraphicsPipeline> pickingPipeline;
    if (m_PickingFragmentShader == nullptr || m_PickingFragmentShader->IsValid() == false ||
        Renderer::CreateRHIEntityPickingPipeline(*m_Device, m_PipelineSpecification, m_VertexShader->GetBinary(),
            m_PickingFragmentShader->GetBinary(), pickingPipeline) == false)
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
    // Surface/Debugの全Pipelineが揃ってから差し替え、Resize途中の部分状態を公開しません。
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
    m_UIPipeline = std::move(uiPipeline);
    m_PickingPipeline = std::move(pickingPipeline);
    return true;
}

bool VulkanSceneRuntime::HasMaterialShaders() const
{
    return m_MaterialVertexShader != nullptr && m_MaterialFragmentShader != nullptr &&
        m_MaterialPickingFragmentShader != nullptr && m_MaterialOutlineFragmentShader != nullptr;
}

bool VulkanSceneRuntime::CreateDefaultTexture()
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
    specification.DebugName = "Vulkan Scene Default White";

    constexpr std::array<uint8_t, 4> white = {255u, 255u, 255u, 255u};
    Ref<RHITexture> texture = m_Device->CreateTexture(
        specification,
        white.data(),
        white.size());
    if (texture == nullptr)
    {
        return false;
    }

    m_DefaultTexture = std::move(texture);
    return true;
}

} // namespace Raven
