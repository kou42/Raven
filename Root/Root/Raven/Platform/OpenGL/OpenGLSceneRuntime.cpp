#include "Raven/Platform/OpenGL/OpenGLSceneRuntime.h"

#include "Raven/Core/Window.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"
#include "Raven/Renderer/RenderCommand.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHICompute.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RHI/RHIOffscreenRenderTarget.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Renderer/RHI/RHISceneMeshRenderer.h"
#include "Raven/UI/Rendering/UIRenderer.h"

namespace Raven
{

// VAOとFramebufferはContext間で共有されないため、UIの描画ResourceをWindowごとに持ちます。
struct OpenGLSceneRuntime::AuxiliaryUIWindow
{
    explicit AuxiliaryUIWindow(Window& window)
        : Frame(window), Renderer(UIRenderer::Create(RHIBackend::OpenGL))
    {
    }

    OpenGLSceneFrameLifecycle Frame;
    Scope<UIRenderer> Renderer;
    // 描画に失敗したWindowは、Closeされるまで描画しません。
    bool FatalError = false;
};

OpenGLSceneRuntime::OpenGLSceneRuntime() = default;

OpenGLSceneRuntime::~OpenGLSceneRuntime()
{
    Shutdown();
}

bool OpenGLSceneRuntime::Init(Window& window,
    const PipelineSpecification& pipelineSpecification,
    const RHIShaderAssetSpecification& vertexShader,
    const RHIShaderAssetSpecification& fragmentShader)
{
    (void)pipelineSpecification;
    (void)vertexShader;
    (void)fragmentShader;
    Shutdown();
    if (window.GetBackend() != RHIBackend::OpenGL || window.MakeContextCurrent() == false)
    {
        return false;
    }
    m_pWindow = &window;
    if (Renderer::TryInit(RHIBackend::OpenGL) == false)
    {
        Shutdown();
        return false;
    }
    m_Frame = CreateScope<OpenGLSceneFrameLifecycle>(window);
    m_FrameTimer = CreateScope<OpenGLFrameTimer>(static_cast<GLFWwindow*>(window.GetNativeWindow()));
    Renderer::SetSceneFrame(m_Frame.get());
    m_Initialized = true;
    return true;
}

RHISceneFrameLifecycle* OpenGLSceneRuntime::GetFrameLifecycle()
{
    return m_Initialized == true && m_FatalError == false ? m_Frame.get() : nullptr;
}

bool OpenGLSceneRuntime::PrepareScene(Scene& scene)
{
    (void)scene;
    return m_Initialized;
}

Ref<RHIOffscreenRenderTarget> OpenGLSceneRuntime::CreateOffscreenRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    RHIDevice* pDevice = m_Initialized == true ? RenderCommand::GetDevice() : nullptr;
    return pDevice != nullptr ? pDevice->CreateOffscreenRenderTarget(specification) : nullptr;
}

bool OpenGLSceneRuntime::BeginOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    return m_Initialized == true && Renderer::BeginImmediateSceneView(renderTarget);
}

void OpenGLSceneRuntime::DiscardOffscreenSceneFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget)
{
    Renderer::CancelImmediateSceneView(renderTarget);
}

bool OpenGLSceneRuntime::CaptureOffscreenSceneFrame(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID)
{
    return m_Initialized == true && Renderer::EndImmediateSceneView(renderTarget, selectedEntityID);
}

Ref<RHIComputeCommandEncoder> OpenGLSceneRuntime::CreateComputeCommandEncoder()
{
    RHIDevice* pDevice = m_Initialized == true ? RenderCommand::GetDevice() : nullptr;
    return pDevice != nullptr ? pDevice->CreateComputeCommandEncoder() : nullptr;
}

bool OpenGLSceneRuntime::CreateAuxiliaryUIWindow(Window& window)
{
    if (m_Initialized == false || &window == m_pWindow ||
        window.GetBackend() != RHIBackend::OpenGL ||
        m_AuxiliaryWindows.find(&window) != m_AuxiliaryWindows.end())
    {
        return false;
    }
    Scope<AuxiliaryUIWindow> state;
    if (window.MakeContextCurrent() == true)
    {
        state = CreateScope<AuxiliaryUIWindow>(window);
    }
    if (m_pWindow->MakeContextCurrent() == false || state == nullptr)
    {
        if (state != nullptr)
        {
            ReleaseAuxiliaryUIWindow(window, state);
        }
        return false;
    }
    m_AuxiliaryWindows.emplace(&window, std::move(state));
    return true;
}

void OpenGLSceneRuntime::DestroyAuxiliaryUIWindow(Window& window)
{
    const auto found = m_AuxiliaryWindows.find(&window);
    if (found == m_AuxiliaryWindows.end())
    {
        return;
    }
    ReleaseAuxiliaryUIWindow(window, found->second);
    m_AuxiliaryWindows.erase(found);
}

void OpenGLSceneRuntime::ReleaseAuxiliaryUIWindow(Window& window, Scope<AuxiliaryUIWindow>& state)
{
    // VAO等は、生成したContextがCurrentの間に破棄します。
    window.MakeContextCurrent();
    state.reset();
    m_pWindow->MakeContextCurrent();
}

RHIFrameResult OpenGLSceneRuntime::RenderAuxiliaryUIWindow(Window& window, const UIDrawList& drawList)
{
    const auto found = m_AuxiliaryWindows.find(&window);
    // MainのFrameを記録している間は、Contextを切り替えません。
    if (m_Initialized == false || m_FatalError == true || found == m_AuxiliaryWindows.end() ||
        found->second->FatalError == true || m_Frame->GetRecordingSerial() != 0)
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
    RHIFrameResult result = state.Frame.BeginFrame();
    if (result == RHIFrameResult::Success)
    {
        // 描画先と統計を、この区間だけ補助Windowへ切り替えます。
        RHISceneFrameLifecycle* pPreviousFrame = RenderCommand::SetSceneFrame(&state.Frame);
        const RHIDrawScope previousScope = Renderer::SetStatisticsScope(RHIDrawScope::AuxiliaryWindow);
        if (window.BindDefaultFramebuffer() == true && window.SetFramebufferViewport() == true &&
            window.ClearDefaultFramebuffer(0.0f, 0.0f, 0.0f, 0.0f) == true)
        {
            state.Renderer->Render(drawList,
                math::Vec2(static_cast<float>(window.GetWidth()), static_cast<float>(window.GetHeight())),
                math::Vec2(static_cast<float>(width), static_cast<float>(height)));
        }
        else
        {
            state.Frame.AbortFrame();
        }
        Renderer::SetStatisticsScope(previousScope);
        RenderCommand::SetSceneFrame(pPreviousFrame);
        // 記録に失敗したFrameは破棄済みです。その場合はEndが失敗し、Presentしません。
        result = RHISceneMeshRenderer::FinishActiveFrame(state.Frame);
    }
    // 次のFrameとEvent処理のため、必ずMain WindowのContextへ戻します。
    const bool restored = m_pWindow->MakeContextCurrent();
    if (result != RHIFrameResult::Success || restored == false)
    {
        state.FatalError = true;
        return RHIFrameResult::FatalError;
    }
    return RHIFrameResult::Success;
}

RHIFrameResult OpenGLSceneRuntime::BeginUpdate()
{
    if (m_Initialized == false || m_FatalError == true)
    {
        return RHIFrameResult::FatalError;
    }
    const RHIFrameResult result = RecordFatal(m_Frame->BeginFrame());
    if (result == RHIFrameResult::Success)
    {
        // Main Windowの描画命令だけを計測します。補助WindowとPresentは区間に含めません。
        // Timestamp間にはCPUから次の命令を待つGPUの空き時間も含まれ得ます。
        m_FrameTimer->Begin();
    }
    return result;
}

void OpenGLSceneRuntime::SubmitUIFrame(const UIDrawList& drawList,
    uint32_t viewportWidth, uint32_t viewportHeight, const math::Vec2& logicalSize)
{
    (void)drawList;
    (void)viewportWidth;
    (void)viewportHeight;
    (void)logicalSize;
}

bool OpenGLSceneRuntime::PrepareFrame()
{
    // 記録に失敗して破棄されたFrameは、Presentへ進めません。
    return m_Initialized == true && m_FatalError == false && m_Frame->GetRecordingSerial() != 0;
}

RHIFrameResult OpenGLSceneRuntime::DrawPreparedFrame()
{
    if (PrepareFrame() == false)
    {
        return RecordFatal(RHIFrameResult::FatalError);
    }
    m_FrameTimer->End();
    return RecordFatal(RHISceneMeshRenderer::FinishActiveFrame(*m_Frame));
}

void OpenGLSceneRuntime::DiscardPreparedFrame()
{
    if (m_Initialized == true)
    {
        m_FrameTimer->End();
        m_Frame->AbortFrame();
    }
}

bool OpenGLSceneRuntime::Resize(uint32_t width, uint32_t height)
{
    return m_Initialized == true && m_FatalError == false && m_Frame->Resize(width, height);
}

uint32_t OpenGLSceneRuntime::GetWidth() const
{
    return m_pWindow != nullptr ? m_pWindow->GetFramebufferWidth() : 0u;
}

uint32_t OpenGLSceneRuntime::GetHeight() const
{
    return m_pWindow != nullptr ? m_pWindow->GetFramebufferHeight() : 0u;
}

RHIFrameResult OpenGLSceneRuntime::RecordFatal(RHIFrameResult result)
{
    if (result == RHIFrameResult::FatalError)
    {
        m_FatalError = true;
    }
    return result;
}

void OpenGLSceneRuntime::Shutdown()
{
    if (m_pWindow == nullptr)
    {
        return;
    }
    for (auto& item : m_AuxiliaryWindows)
    {
        ReleaseAuxiliaryUIWindow(*item.first, item.second);
    }
    m_AuxiliaryWindows.clear();
    // 以降のGPU Resourceは、Main WindowのContextで解放します。
    m_pWindow->MakeContextCurrent();
    DiscardPreparedFrame();
    Renderer::SetSceneFrame(nullptr);
    m_FrameTimer.reset();
    m_Frame.reset();
    RenderCommand::Shutdown();
    m_pWindow = nullptr;
    m_Initialized = false;
    m_FatalError = false;
}

} // namespace Raven
