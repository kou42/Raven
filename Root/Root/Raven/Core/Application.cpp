#include "Application.h"
#include "Raven/Core/Input.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#include "Raven/Platform/OpenGL/OpenGLContext.h"
#include "Raven/UI/Navigation/UIScreen.h"
#include "Raven/Renderer/RendererFrameDiagnostics.h"
#include "Raven/Scene/SceneGame.h"
#include "Raven/Physics/Debug/ConservationDebugPanel.h"
#include "Raven/Physics/Debug/PhysicsDebugImmediatePanel.h"
#include "../Renderer/Renderer.h"
#include "Raven/Renderer/RHI/RHISceneFrameLifecycle.h"
#include "Raven/Renderer/RHI/RHIExplicitSceneRuntimeFactory.h"
#include "Raven/Renderer/RHI/RHIDevice.h"
#include "Raven/Renderer/RenderCommand.h"
#ifdef _WIN32
#include "Raven/Platform/DirectX12/DX12SceneContext.h"
#include "Raven/Platform/DirectX12/DX12SceneRHIDevice.h"
#endif
#include "Raven/UI/Screens/LoadingScreen.h"
#include "Raven/UI/Rendering/UIRenderer.h"
#include "Raven/UI/Text/UIFontAtlasBuilder.h"
#include "Raven/UI/Widgets/UIButton.h"
#include "Raven/UI/Widgets/UIPanel.h"
#include "Raven/UI/Widgets/UISlider.h"
#include "Raven/UI/Widgets/UISplitter.h"
#include "Raven/UI/Widgets/UIInputText.h"
#include "Raven/UI/Widgets/UIWindow.h"
#include "Raven/UI/Docking/UIDockSpace.h"

#include <GLFW/glfw3.h>

#include <algorithm>

namespace Raven
{

namespace
{
// 通常ApplicationとExplicit Sceneで同じFrame時間の規則を使用します。
// 時計の巻き戻りは0秒に丸め、Debugger停止やWindow移動による長時間停止は
// 0.25秒に制限してPhysics/Animationへ過大なdtを渡しません。
float CalculateFrameDeltaTime(double currentTime, double& previousTime)
{
    const double elapsed = currentTime - previousTime;
    previousTime = currentTime;
    return static_cast<float>(std::clamp(elapsed, 0.0, 0.25));
}

UIKey ToUIKey(int keyCode)
{
    switch (keyCode)
    {
    case GLFW_KEY_TAB: return UIKey::Tab;
    case GLFW_KEY_ESCAPE: return UIKey::Escape;
    case GLFW_KEY_ENTER: return UIKey::Enter;
    case GLFW_KEY_SPACE: return UIKey::Space;
    case GLFW_KEY_LEFT: return UIKey::Left;
    case GLFW_KEY_RIGHT: return UIKey::Right;
    case GLFW_KEY_HOME: return UIKey::Home;
    case GLFW_KEY_END: return UIKey::End;
    case GLFW_KEY_UP: return UIKey::Up;
    case GLFW_KEY_DOWN: return UIKey::Down;
    case GLFW_KEY_BACKSPACE: return UIKey::Backspace;
    case GLFW_KEY_DELETE: return UIKey::Delete;
    case GLFW_KEY_A: return UIKey::A;
    case GLFW_KEY_C: return UIKey::C;
    case GLFW_KEY_V: return UIKey::V;
    case GLFW_KEY_X: return UIKey::X;
    case GLFW_KEY_Y: return UIKey::Y;
    case GLFW_KEY_Z: return UIKey::Z;
    default: return UIKey::Unknown;
    }
}
} // namespace

Application::Application()
    : Application(ApplicationSpecification{})
{
}

Ref<RHIComputeCommandEncoder> Application::CreateSceneComputeEncoder()
{
#ifdef _WIN32
    if (auto* context = dynamic_cast<DX12SceneContext*>(m_SceneFrame); context != nullptr)
    {
        // Encoder は Device アダプターを所有せず、既存の Scene Context にフレーム作業を渡します。
        DX12SceneRHIDevice device(*context);
        return device.CreateComputeCommandEncoder();
    }
#endif
    if (auto* device = RenderCommand::GetDevice(); device != nullptr)
    {
        return device->CreateComputeCommandEncoder();
    }
    return nullptr;
}

Application::Application(const ApplicationSpecification& specification)
    : m_RavenUIEnabled(specification.EnableRavenUI)
    , m_PhysicsDebugImmediatePanelEnabled(specification.EnablePhysicsDebugImmediatePanel)
    , m_PhysicsDebugImmediateFont(specification.PhysicsDebugImmediateFont)
    , m_RuntimeUIFont(specification.RuntimeUIFont)
{
    // WindowはRendererとUIより先に生成します。
    // 選択BackendのGraphics ContextもWindow側で準備されるため、以降のGPU関連初期化より前である必要があります。
    m_Window = Window::Create(specification.WindowProperties);
    if (m_Window == nullptr)
    {
        m_Running = false;
        return;
    }

    // Main Windowの所有権は従来どおりApplicationが保持し、Managerには借用登録します。
    m_MainWindowID = m_WindowManager.RegisterWindow(*m_Window);

    // OS/Window由来のEventをApplicationへ集約します。
    // Application::OnEvent()から後積みLayer優先で逆順伝播することで、
    // 将来的にEditor/GizmoがRuntime入力より先にEventを消費できる構造にしています。
    m_Window->SetEventCallback([this](Event& event)
        {
            OnEvent(event);
        });

    // プログラムからのSetFocus/SetText/Tree変更もUIContext経由でOS側IMEへ同期します。
    m_UIContext.SetIMECancelCallback([this]()
        {
            if (m_Window != nullptr)
            {
                m_Window->CancelIMEComposition();
            }
        });

    // WindowsのIME候補Windowが必要とするCaret座標は、Focus中のUIInputTextだけが提供します。
    // WindowへUI型を依存させずApplicationで橋渡しし、他WidgetではOS既定の位置を維持します。
    m_Window->SetIMECaretPositionCallback([this](float& x, float& y)
        {
            if (m_RavenUIEnabled == false)
            {
                return false;
            }
            UIInputText* input = dynamic_cast<UIInputText*>(m_UIContext.GetFocusedElement());
            if (input == nullptr)
            {
                return false;
            }
            const math::Vec2 caret = input->GetIMECaretScreenPosition();
            x = caret.x;
            y = caret.y;
            return true;
        });

    // Renderer/RuntimeはWindowと同じBackendを明示的に受け取ります。
    // OpenGLはLegacy CommandList、DX12/VulkanはExplicit Runtimeを選択し、
    // 未対応BackendをOpenGLへ暗黙fallbackせず初期化段階で失敗させます。
    // Window初期化後、Scene/UI生成前にFrame境界の所有者を確定します。
    const RHIBackend backend = m_Window->GetBackend();
    const bool explicitBackend =
        backend == RHIBackend::DirectX12 || backend == RHIBackend::Vulkan;

    if (explicitBackend == true)
    {
        // DX12/VulkanはLegacy RenderCommandを生成せず、Scene Runtimeが
        // Context / Device / Frame Lifecycleを一つの所有境界で管理します。
        m_ExplicitSceneRuntime = RHIExplicitSceneRuntimeFactory::Create(backend);
        if (m_ExplicitSceneRuntime == nullptr ||
            m_ExplicitSceneRuntime->Init(*m_Window,
                specification.ExplicitScene.Pipeline,
                specification.ExplicitScene.VertexShader,
                specification.ExplicitScene.FragmentShader) == false)
        {
            m_Running = false;
            return;
        }

        m_SceneFrame = m_ExplicitSceneRuntime->GetFrameLifecycle();
        if (m_SceneFrame == nullptr)
        {
            m_ExplicitSceneRuntime->Shutdown();
            m_ExplicitSceneRuntime.reset();
            m_Running = false;
            return;
        }

        Renderer::SetExplicitSceneMode(true);

        // Raven UIはCPU DrawListを構築し、Explicit Runtimeが同一Frameへ記録します。
    }
    else
    {
        // OpenGLは既存Legacy CommandListとApplication所有Lifecycleを維持します。
        if (Renderer::TryInit(backend) == false)
        {
            m_Running = false;
            return;
        }

        m_OwnedSceneFrame = RHISceneFrameLifecycle::Create(*m_Window);
        m_SceneFrame = m_OwnedSceneFrame.get();
        if (m_SceneFrame == nullptr)
        {
            m_Running = false;
            return;
        }
        Renderer::SetSceneFrame(m_SceneFrame);
        Renderer::SetExplicitSceneMode(false);
    }

    // ========================================================================
    // Raven UI renderer lifecycle
    // ========================================================================
    // Applicationは具体的なOpenGLUIRendererを直接生成しません。
    // UIRenderer::Create()が現在のRendererAPIに対応するbackendを選択するため、
    // Core層へOpenGL固有型を持ち込まずにMain Window用UIContextへ描画実装を注入できます。
    if (m_RavenUIEnabled == true)
    {
        m_UIContext.SetRenderer(UIRenderer::Create(m_Window->GetBackend()));
        ConfigureUIClipboard(m_UIContext, m_MainWindowID);
        if (m_RuntimeUIFont == nullptr && specification.RuntimeUIFontPath.empty() == false)
        {
            // Texture生成にはBackendのDevice/Contextが必要なので、WindowとRendererの
            // 初期化後、PanelのAttach前に一度だけ構築します。各Panelは同じRefを共有し、
            // Scene交換でもAtlasのLifetimeをApplication側に維持します。
            std::vector<std::uint32_t> codepoints;
            for (std::uint32_t codepoint = 32u; codepoint <= 126u; ++codepoint)
            {
                codepoints.push_back(codepoint);
            }
            // 通常Editorの英語Captionと記号に用途側の必要文字を追加し、全文字の
            // Rasterizeによる起動時間・Atlas容量の増大を避けます。未収録文字は?へ代替します。
            codepoints.insert(codepoints.end(), { 0x2026u, 0x2190u, 0x2191u,
                0x2192u, 0x2193u, 0x25B6u, 0x25BCu, 0xFFFDu });
            codepoints.insert(codepoints.end(), specification.RuntimeUIFontAdditionalCodepoints.begin(),
                specification.RuntimeUIFontAdditionalCodepoints.end());
            UIFontAtlasBuildOptions options;
            options.PixelHeight = 18.0f;
            auto font = CreateRef<UIFontAtlas>();
            UIFontAtlasBuildFailure failure = UIFontAtlasBuildFailure::None;
            if (UIFontAtlasBuilder::BuildFromFile(specification.RuntimeUIFontPath,
                codepoints, options, *font, &failure) == true)
            {
                m_RuntimeUIFont = std::move(font);
                std::cout << "[Raven UI] Runtime font loaded: "
                    << specification.RuntimeUIFontPath << '\n';
            }
            else
            {
                // Sceneや診断処理は継続しますが、文字を表示できないことを起動ログに
                // 明示します。null FontをWidgetへ渡す既存の安全な描画省略は維持します。
                std::cerr << "[Raven UI] Runtime font creation failed: path="
                    << specification.RuntimeUIFontPath << " stage="
                    << static_cast<int>(failure) << '\n';
            }
        }
    }

#if defined(_DEBUG)
    if (m_RavenUIEnabled == true)
    {
        m_UITreeMutationValidationAttached =
            m_UIContext.GetRootElement().AddChild(
                UITreeMutationValidation::Create(m_UIContext)) != nullptr;

    // ========================================================================
    // Raven UI retained-mode / layout / interaction validation panel
    // ========================================================================
    // GPU描画経路とRetained Treeに加え、Button / Slider / SplitterのInteractionを確認します。
    // Mouse入力はWindow -> Core Event -> Application -> UIContextの経路で届くため、
    // pollingに依存せず実際の入力Eventと同じタイミングでHit Test / Capture / State遷移を検証できます。
    //
    // このTreeはApplication起動時に一度だけ生成され、以降はUIContextのRoot ElementがLifetimeを所有します。
    // Editor Widget導入後はApplication直下の検証Treeを削除し、各UI LayerがRoot以下へ必要なElementを構築します。
    auto validationPanel = CreateScope<UIPanel>();
    validationPanel->SetPosition(math::Vec2(24.0f, 48.0f));
    validationPanel->SetSize(math::Vec2(360.0f, 190.0f));
    validationPanel->SetBackgroundColor(math::Vec4(0.05f, 0.08f, 0.14f, 0.96f));
    validationPanel->SetLayoutMode(UILayoutMode::Vertical);
    validationPanel->SetPadding(12.0f);
    validationPanel->SetSpacing(10.0f);

    auto headerButton = CreateScope<UIButton>();
    headerButton->SetSize(math::Vec2(336.0f, 42.0f));
    headerButton->SetFocusable(true);
    headerButton->SetNormalColor(math::Vec4(0.10f, 0.28f, 0.55f, 1.0f));
    headerButton->SetHoveredColor(math::Vec4(0.16f, 0.40f, 0.72f, 1.0f));
    headerButton->SetPressedColor(math::Vec4(0.07f, 0.20f, 0.42f, 1.0f));
    headerButton->SetFocusedColor(math::Vec4(0.24f, 0.48f, 0.86f, 1.0f));
    headerButton->SetOnClick([]()
        {
            std::cout << "Raven UI validation button clicked" << std::endl;
        });
    validationPanel->AddChild(std::move(headerButton));

    // Splitter検証Rowです。
    // Splitter自身はPanelを知らずDrag差分だけを返し、利用側が左右PanelのPreferredSizeへ反映します。
    // この接続方式をそのままEditorのHierarchy / Inspector / Game View等へ再利用できます。
    auto horizontalRow = CreateScope<UIPanel>();
    horizontalRow->SetSize(math::Vec2(336.0f, 62.0f));
    horizontalRow->SetBackgroundColor(math::Vec4(0.08f, 0.11f, 0.18f, 1.0f));
    horizontalRow->SetLayoutMode(UILayoutMode::Horizontal);
    horizontalRow->SetPadding(UIThickness(8.0f, 9.0f));
    horizontalRow->SetSpacing(8.0f);

    auto leftPanel = CreateScope<UIPanel>();
    leftPanel->SetSize(math::Vec2(120.0f, 44.0f));
    leftPanel->SetMinSize(math::Vec2(72.0f, 44.0f));
    leftPanel->SetMaxSize(math::Vec2(224.0f, 44.0f));
    leftPanel->SetBackgroundColor(math::Vec4(0.18f, 0.48f, 0.32f, 1.0f));
    UIPanel* leftPanelElement = leftPanel.get();
    horizontalRow->AddChild(std::move(leftPanel));

    auto splitter = CreateScope<UISplitter>();
    splitter->SetSize(math::Vec2(8.0f, 44.0f));
    splitter->SetOrientation(UISplitterOrientation::Vertical);

    auto rightPanel = CreateScope<UIPanel>();
    rightPanel->SetSize(math::Vec2(176.0f, 44.0f));
    rightPanel->SetMinSize(math::Vec2(72.0f, 44.0f));
    rightPanel->SetMaxSize(math::Vec2(224.0f, 44.0f));
    rightPanel->SetBackgroundColor(math::Vec4(0.42f, 0.20f, 0.55f, 1.0f));
    UIPanel* rightPanelElement = rightPanel.get();

    splitter->SetOnDragDelta([leftPanelElement, rightPanelElement](float delta)
        {
            if (leftPanelElement == nullptr || rightPanelElement == nullptr)
            {
                return;
            }

            // Row content幅320pxからSplitter 8pxとSpacing 16pxを除いた296pxを左右Panelで共有します。
            // 片側だけをResizeするとRow全体の幅が変化するため、反対側へ同量を返して合計幅を維持します。
            constexpr float panelTotalWidth = 296.0f;
            const float currentLeftWidth = leftPanelElement->GetPreferredSize().x;
            const float newLeftWidth = std::clamp(currentLeftWidth + delta, 72.0f, 224.0f);
            const float newRightWidth = panelTotalWidth - newLeftWidth;

            leftPanelElement->SetPreferredSize(math::Vec2(newLeftWidth, 44.0f));
            rightPanelElement->SetPreferredSize(math::Vec2(newRightWidth, 44.0f));
        });

    horizontalRow->AddChild(std::move(splitter));
    horizontalRow->AddChild(std::move(rightPanel));
    validationPanel->AddChild(std::move(horizontalRow));

    // SliderはCapture中にElement外へPointerが出ても値更新を継続します。
    // Focus Lost時にはApplicationがCancelMouseCapture()を呼ぶため、Mouse Upが戻らなくてもDraggingは残りません。
    auto footerSlider = CreateScope<UISlider>();
    footerSlider->SetSize(math::Vec2(336.0f, 42.0f));
    footerSlider->SetFocusable(true);
    footerSlider->SetRange(0.0f, 1.0f);
    footerSlider->SetValue(0.35f);
    footerSlider->SetKeyboardStep(0.05f);
    footerSlider->SetOnValueChanged([](float value)
        {
            std::cout << "Raven UI validation slider: " << value << std::endl;
        });
    validationPanel->AddChild(std::move(footerSlider));

    m_UIContext.GetRootElement().AddChild(std::move(validationPanel));

    // Phase 6 / 12 接続検証用の論理Windowです。既存Editorは変更せず、
    // タイトルバー移動・右下Resize・画面外Releaseによる補助Window生成を確認できます。
    auto logicalWindow = CreateScope<UIWindow>();
    logicalWindow->SetTitle("Raven UI Floating Window");
    logicalWindow->SetPosition(math::Vec2(420.0f, 48.0f));
    logicalWindow->SetSize(math::Vec2(320.0f, 240.0f));
    UIWindow* logicalWindowHandle = logicalWindow.get();
    if (m_UIContext.AddRootChild(std::move(logicalWindow)) != nullptr)
    {
        BindUIWindowViewportTransfer(m_MainWindowID, *logicalWindowHandle);
    }
    }
#endif

}

void Application::ConfigureUIClipboard(UIContext& context, WindowID windowID)
{
    // WidgetにGLFW handleを保持させず、毎回Registryから生存中のWindowを解決します。
    // Tabを別Contextへ移譲した後も、移動先WindowのClipboard接続が使われます。
    context.SetClipboard(
        [this, windowID]() -> std::string
        {
            Window* window = m_WindowManager.GetWindow(windowID);
            if (window == nullptr)
            {
                return {};
            }
            const char* text = glfwGetClipboardString(static_cast<GLFWwindow*>(window->GetNativeWindow()));
            return text != nullptr ? std::string(text) : std::string{};
        },
        [this, windowID](const std::string& text)
        {
            Window* window = m_WindowManager.GetWindow(windowID);
            if (window != nullptr)
            {
                glfwSetClipboardString(static_cast<GLFWwindow*>(window->GetNativeWindow()), text.c_str());
            }
        });
}

Application::~Application()
{
    // ========================================================================
    // Shutdown order
    // ========================================================================
    // Application LayerはActive Sceneを借用している可能性があります。
    // Cloth/Jelly Demo LayerのようにOnDetach()でScene Entityを破棄するLayerがあるため、
    // Sceneより先にLayerをDetachして生成者自身へ破棄責務を返します。
    //
    // AttachはPushされた順に行われるため、終了時は逆順にDetachします。
    // 後から積まれたEditor/Overlayが前のLayerへ依存する場合でも、スタックと同じLIFOで解放することで
    // 依存先より先に依存元を終了できます。
    for (auto it = m_Layers.rbegin(); it != m_Layers.rend(); ++it)
    {
        if (*it != nullptr)
        {
            (*it)->OnDetach();
        }
    }

    // OnDetach()後もScopeを保持し続けるとLayer DestructorがGraphics Contextの破棄後まで遅延します。
    // Layerが保持するGPU/Editor Resourceを有効なContext中に解放するため、ここで所有権も破棄します。
    m_Layers.clear();

    // ========================================================================
    // Scene shutdown
    // ========================================================================
    // 1. virtual OnDestroy()ではSceneGame等の派生Sceneが、自身で直接所有するEntity Handleや
    //    Renderer Resource等の固有状態を整理します。
    // 2. 続く基底Scene::OnDestroy()ではScene内部LayerをLIFO順にOnDetach()してから、
    //    所有者が取りこぼした残存EntityをECS全体から最終Sweepします。
    //
    // 派生Scene側に「必ずScene::OnDestroy()を呼ぶ」という規約を要求しないことが重要です。
    // 新しいScene実装でbase呼び出しを忘れても、Applicationが共通の最終終了処理を保証します。
    // Sceneの二段階CleanupはSceneManagerへ集約します。
    m_SceneManager.Shutdown();
    // Audio backendはSceneが停止した後、Window/Platform resourceが有効な間に終了します。
    m_AudioService.Shutdown();

    // OpenGL補助WindowはContext間でGPU資産を共有し、DX12/VulkanはDevice/Queueを共有します。
    // Main Windowが破棄される前に補助WindowのCleanup/VAO解放とGPU Fence待機を完了させます。
    // 外部参照が残る場合はShutdownOwnedWindowsがfalseを返すため、
    // 補助Windowの利用側はOnDetach()で専用VAO/FBO参照を解放してください。
    const bool auxiliaryWindowsClosed = m_WindowManager.ShutdownOwnedWindows();
    m_AuxiliaryUIContexts.clear();
    FlushPendingClosedUIChildren();
    assert(auxiliaryWindowsClosed == true);

    // Frame境界が借用するMain Windowより先にBackend側のFrame状態を解放します。
    Renderer::SetSceneFrame(nullptr);
    m_SceneFrame = nullptr;
    m_OwnedSceneFrame.reset();
    if (m_ExplicitSceneRuntime != nullptr)
    {
        m_ExplicitSceneRuntime->DiscardPreparedFrame();
        m_ExplicitSceneRuntime->Shutdown();
        m_ExplicitSceneRuntime.reset();
    }
    Renderer::SetExplicitSceneMode(false);
}

WindowID Application::CreateUIWindow(const WindowSpecification& specification)
{
    const bool openGL = m_Window->GetBackend() == RHIBackend::OpenGL;
    const bool explicitUI = (m_Window->GetBackend() == RHIBackend::DirectX12 ||
        m_Window->GetBackend() == RHIBackend::Vulkan) && m_ExplicitSceneRuntime != nullptr;
    if (m_RavenUIEnabled == false || specification.Backend != m_Window->GetBackend() ||
        (openGL == false && explicitUI == false))
    {
        // 未対応Backendや異なるBackendのWindowへGPU資源を渡しません。
        return 0;
    }
    auto callbackID = std::make_shared<WindowID>(0);
    const WindowID id = m_WindowManager.CreateManagedWindow(specification,
        [this, callbackID](Event& event)
        {
            if (*callbackID != 0)
            {
                OnAuxiliaryUIEvent(*callbackID, event);
            }
        });
    *callbackID = id;
    if (id == 0)
    {
        return 0;
    }
    Window* window = m_WindowManager.GetWindow(id);
    if (window == nullptr ||
        (openGL == true && window->MakeContextCurrent() == false) ||
        (explicitUI == true && m_ExplicitSceneRuntime->CreateAuxiliaryUIWindow(*window) == false))
    {
        m_WindowManager.UnregisterWindow(id);
        if (openGL == true)
        {
            m_Window->MakeContextCurrent();
        }
        return 0;
    }
    auto context = CreateScope<UIContext>();
    ConfigureUIClipboard(*context, id);
    // UIの見た目とユーザー指定倍率はOS Windowごとに初期化される値ではないため、
    // Main Windowの設定を引き継ぎます。OS由来のDPIだけは各WindowのBeginFrameで同期します。
    context->SetTheme(m_UIContext.GetTheme());
    context->SetUserScale(m_UIContext.GetUserScale());
    // VAOはContext間で共有されないため、補助WindowをCurrentにしてRendererを生成します。
    if (openGL == true)
    {
        context->SetRenderer(UIRenderer::Create(window->GetBackend()));
    }
    // Explicit BackendのDrawListは共有DeviceのRuntimeへ渡し、UIContextはCPU Treeのみ所有します。
    m_AuxiliaryUIContexts.emplace(id, std::move(context));
    // CloseCleanupでGPU資産とUIContextを解放し、寿命をOS Windowより短くします。
    const bool restored = openGL == false || m_Window->MakeContextCurrent();
    // CleanupをLifecycleより先に登録し、途中失敗でもWindow破棄前にRendererを解放します。
    const bool cleanupRegistered = m_WindowManager.SetWindowCloseCleanup(id,
        [this, id](Window& closingWindow)
        {
            if (m_ExplicitSceneRuntime != nullptr)
            {
                m_ExplicitSceneRuntime->DestroyAuxiliaryUIWindow(closingWindow);
            }
            const auto it = m_AuxiliaryUIContexts.find(id);
            if (it == m_AuxiliaryUIContexts.end())
            {
                return;
            }

            // OS補助Windowを閉じても通常Widgetの所有権を失わないようMainへ戻します。
            // DetachChildが旧WindowのCapture/Focus/IMEを解除します。
            // Rootの内部Popup/TooltipはContext固有なので移動せずContextと共に破棄します。
            UIContext& source = *it->second;
            // MainのFrame中でもWindow Closeは発生し得ます。Widgetは破棄せず一時退避し、
            // 元Dockへの復帰やMain Root追加はMain EndFrame後にまとめて実行します。
            DetachedDockTab dockRecord;
            bool hasDockRecord = false;
            const auto detached = m_DetachedDockTabs.find(id);
            if (detached != m_DetachedDockTabs.end())
            {
                dockRecord = detached->second;
                hasDockRecord = true;
                m_DetachedDockTabs.erase(detached);
            }
            std::vector<UIElement*> children;
            for (const auto& child : source.GetRootElement().GetChildren())
            {
                if (child != nullptr)
                {
                    children.push_back(child.get());
                }
            }
            for (UIElement* child : children)
            {
                Scope<UIElement> content = source.DetachRootChild(child);
                if (content != nullptr)
                {
                    const bool isDockContent =
                        hasDockRecord == true && child == dockRecord.Content;
                    m_PendingClosedUIChildren.push_back(PendingClosedUIChild{
                        std::move(content), isDockContent ? dockRecord : DetachedDockTab{},
                        isDockContent });
                }
            }

            // Window破棄前にRendererを破棄します。OpenGLでは所属ContextがCurrentです。
            m_AuxiliaryUIContexts.erase(it);
        });
    if (restored == false || cleanupRegistered == false ||
        (openGL == true && m_WindowManager.AttachFrameLifecycle(id) == false))
    {
        // 登録失敗時も補助WindowのContextでRendererを破棄します。
        if (openGL == true)
        {
            window->MakeContextCurrent();
        }
        if (explicitUI == true)
        {
            m_ExplicitSceneRuntime->DestroyAuxiliaryUIWindow(*window);
        }
        m_AuxiliaryUIContexts.erase(id);
        m_WindowManager.UnregisterWindow(id);
        if (openGL == true)
        {
            m_Window->MakeContextCurrent();
        }
        return 0;
    }
    // 補助Window側にもMain Windowと同じIME取消/Caret通知を結びます。
    // CallbackはWindow破棄と同時に消えるため、WindowIDでContextの生存を確認します。
    UIContext* auxiliaryUI = GetWindowUIContext(id);
    auxiliaryUI->SetIMECancelCallback([this, id]()
        {
            Window* target = m_WindowManager.GetWindow(id);
            if (target != nullptr)
            {
                target->CancelIMEComposition();
            }
        });
    window->SetIMECaretPositionCallback([this, id](float& x, float& y)
        {
            UIContext* target = GetWindowUIContext(id);
            if (target == nullptr)
            {
                return false;
            }
            UIInputText* input = dynamic_cast<UIInputText*>(target->GetFocusedElement());
            if (input == nullptr)
            {
                return false;
            }
            const math::Vec2 caret = input->GetIMECaretScreenPosition();
            x = caret.x;
            y = caret.y;
            return true;
        });
    return id;
}

WindowID Application::DetachDockTabToNewWindow(
    WindowID sourceID, UIDockSpace& dock, std::uint64_t leafId,
    std::uint64_t tabId, const WindowSpecification& specification)
{
    UIContext* source = GetWindowUIContext(sourceID);
    if (m_RavenUIEnabled == false || source == nullptr ||
        dock.GetContext() != source || source->IsFrameActive() == true ||
        m_WindowManager.IsWindowClosePending(sourceID) == true)
    {
        return 0;
    }
    UITabView* view = dock.GetTabView(leafId);
    if (view == nullptr || view->GetModel().FindTab(tabId) == nullptr ||
        view->GetTabContent(tabId) == nullptr)
    {
        return 0;
    }

    // Dock Modelを変更する前にWindow生成を完了させます。
    // OS Window生成失敗時はTab Contentと選択状態を元のPaneに残します。
    const WindowID destinationID = CreateUIWindow(specification);
    if (destinationID == 0)
    {
        return 0;
    }
    UIContext* destination = GetWindowUIContext(destinationID);
    if (destination == nullptr)
    {
        m_WindowManager.UnregisterWindow(destinationID);
        return 0;
    }
    destination->SetTheme(source->GetTheme());
    destination->SetUserScale(source->GetUserScale());

    // Extract後はTab位置と選択が変わるため、移譲前の状態を値で保持します。
    const auto& sourceTabs = view->GetModel().GetTabs();
    const auto position = std::find_if(sourceTabs.begin(), sourceTabs.end(),
        [tabId](const UITabItem& item) { return item.Id == tabId; });
    const std::size_t tabIndex = static_cast<std::size_t>(position - sourceTabs.begin());
    const std::uint64_t selectedTabId = view->GetModel().GetSelectedTabId();
    UITabItem tab;
    Scope<UIElement> content = dock.ExtractTabForWindow(leafId, tabId, tab);
    if (content == nullptr)
    {
        m_WindowManager.UnregisterWindow(destinationID);
        return 0;
    }
    // 非選択TabはContentが非表示なので、新Windowへ渡す前に表示状態を戻します。
    content->SetVisible(true);
    UIElement* raw = content.get();
    if (destination->AddRootChild(std::move(content)) != raw)
    {
        // 通常は到達しません。Root追加失敗でも空Windowは残しません。
        m_WindowManager.UnregisterWindow(destinationID);
        return 0;
    }
    // Rootへの追加が完了してから登録し、失敗した生成経路を復帰対象にしません。
    m_DetachedDockTabs[destinationID] = DetachedDockTab{
        sourceID, &dock, raw, leafId, tab.Id, tab.Title, tab.Closable,
        tabIndex, selectedTabId, static_cast<std::uint64_t>(destinationID) };
    return destinationID;
}

std::vector<UIDockTabRestoreRecord> Application::GetDetachedDockTabs(
    WindowID sourceID, const UIDockSpace& dock) const
{
    const auto contextFor = [this](WindowID id) -> const UIContext*
    {
        if (id == m_MainWindowID)
        {
            return &m_UIContext;
        }
        const auto found = m_AuxiliaryUIContexts.find(id);
        return found != m_AuxiliaryUIContexts.end() ? found->second.get() : nullptr;
    };
    const UIContext* source = contextFor(sourceID);
    std::vector<UIDockTabRestoreRecord> records;
    if (source == nullptr || dock.GetContext() != source)
    {
        return records;
    }
    const auto append = [&](const DetachedDockTab& record)
    {
        if (record.SourceID == sourceID && record.Dock == &dock)
        {
            records.push_back({ { record.LeafID, { record.TabID, record.Title, record.Closable } },
                record.TabIndex, record.SelectedTabId, record.DetachOrder });
        }
    };
    for (const auto& item : m_DetachedDockTabs)
    {
        const UIContext* owner = contextFor(item.first);
        if (owner == nullptr)
        {
            continue;
        }
        // 登録時のraw pointerを逆参照せず、現在もそのWindowのRootが所有しているか照合します。
        // 別Treeへ移ったContentや破棄済みContentを保存対象へ復活させません。
        const auto& children = owner->GetRootElement().GetChildren();
        if (std::any_of(children.begin(), children.end(),
            [&](const auto& child) { return child.get() == item.second.Content; }) == true)
        {
            append(item.second);
        }
    }
    // Main Closeと補助Closeが同じPollEventsに届く場合は、WindowのCleanupが完了しても
    // 元Dockへの復帰は次のFrame境界待ちです。Scopeが所有する待機Contentも保存に含めます。
    for (const PendingClosedUIChild& pending : m_PendingClosedUIChildren)
    {
        if (pending.HasDockTab == true && pending.Content != nullptr)
        {
            append(pending.DockTab);
        }
    }
    return records;
}

WindowID Application::DetachUIRootChildToNewWindow(
    WindowID sourceID, UIElement* child, const WindowSpecification& specification)
{
    UIContext* source = GetWindowUIContext(sourceID);
    if (source == nullptr || child == nullptr ||
        child->GetParent() != &source->GetRootElement() ||
        source->IsFrameActive() == true ||
        m_WindowManager.IsWindowClosePending(sourceID) == true)
    {
        return 0;
    }

    // OS Windowを先に確保し、成功した場合だけ既存Widgetの所有権を移します。
    // 失敗時は空の補助Windowだけを破棄し、元のUI Treeを変更しません。
    const WindowID destinationID = CreateUIWindow(specification);
    if (destinationID == 0)
    {
        return 0;
    }
    // Main以外の補助Windowから切り離す場合も移動元のTheme/ユーザー倍率を継承します。
    // 新Windowはまだ空なので、Widgetを追加する前に設定を確定させます。
    UIContext* destination = GetWindowUIContext(destinationID);
    if (destination != nullptr)
    {
        destination->SetTheme(source->GetTheme());
        destination->SetUserScale(source->GetUserScale());
    }
    if (TransferUIRootChild(sourceID, destinationID, child) == false)
    {
        m_WindowManager.UnregisterWindow(destinationID);
        return 0;
    }
    return destinationID;
}

bool Application::RequestDetachDockTabToNewWindow(
    WindowID sourceID, UIDockSpace& dock, std::uint64_t leafId,
    std::uint64_t tabId, const WindowSpecification& specification,
    UIDetachCompleted onCompleted)
{
    UIContext* source = GetWindowUIContext(sourceID);
    if (m_RavenUIEnabled == false || source == nullptr ||
        dock.GetContext() != source ||
        m_WindowManager.IsWindowClosePending(sourceID) == true)
    {
        return false;
    }
    UITabView* view = dock.GetTabView(leafId);
    if (view == nullptr || view->GetModel().FindTab(tabId) == nullptr ||
        view->GetTabContent(tabId) == nullptr)
    {
        return false;
    }
    for (const PendingDockTabDetach& pending : m_PendingDockTabDetaches)
    {
        if (pending.SourceID == sourceID && pending.Dock == &dock &&
            pending.LeafID == leafId && pending.TabID == tabId)
        {
            return false;
        }
    }
    m_PendingDockTabDetaches.push_back(PendingDockTabDetach{
        sourceID, &dock, leafId, tabId, specification, std::move(onCompleted) });
    return true;
}

bool Application::RequestDetachUIRootChildToNewWindow(
    WindowID sourceID, UIElement* child, const WindowSpecification& specification,
    UIDetachCompleted onCompleted)
{
    UIContext* source = GetWindowUIContext(sourceID);
    if (m_RavenUIEnabled == false || source == nullptr || child == nullptr ||
        m_WindowManager.IsWindowClosePending(sourceID) == true)
    {
        return false;
    }

    // Pointerを直接逆参照せず、所有Rootの生存Childと同一性を照合します。
    // Frame中のWidget削除や二重予約はFlush時にも再検証します。
    bool found = false;
    for (const auto& item : source->GetRootElement().GetChildren())
    {
        if (item.get() == child)
        {
            found = true;
            break;
        }
    }
    if (found == false)
    {
        return false;
    }
    for (const PendingUIDetach& pending : m_PendingUIDetaches)
    {
        if (pending.SourceID == sourceID && pending.Child == child)
        {
            return false;
        }
    }
    m_PendingUIDetaches.push_back(
        PendingUIDetach{ sourceID, child, specification, std::move(onCompleted) });
    return true;
}

void Application::FlushPendingClosedUIChildren()
{
    if (m_UIContext.IsFrameActive() == true)
    {
        return;
    }
    // 復帰先のDockが削除済みでも生ポインタを逆参照せず、元Contextの生存Treeで確認します。
    // Close済みの別Windowへは戻さずMain Rootへ退避させます。
    std::vector<PendingClosedUIChild> pending;
    pending.swap(m_PendingClosedUIChildren);
    for (PendingClosedUIChild& entry : pending)
    {
        bool restored = false;
        if (entry.HasDockTab == true)
        {
            const DetachedDockTab& record = entry.DockTab;
            UIContext* original = GetWindowUIContext(record.SourceID);
            if (original != nullptr && original->IsFrameActive() == false &&
                m_WindowManager.IsWindowClosePending(record.SourceID) == false)
            {
                const auto isAlive = [&](const auto& self, const UIElement& parent) -> bool
                {
                    for (const auto& child : parent.GetChildren())
                    {
                        if (child.get() == record.Dock)
                        {
                            return true;
                        }
                        if (self(self, *child) == true)
                        {
                            return true;
                        }
                    }
                    return false;
                };
                if (isAlive(isAlive, original->GetRootElement()) == true)
                {
                    UITabView* view = record.Dock->GetTabView(record.LeafID);
                    const UIDockNode* leaf =
                        record.Dock->GetLayout().FindNode(record.LeafID);
                    if (view != nullptr && leaf != nullptr &&
                        leaf->GetTabs() != nullptr &&
                        view->GetModel().FindTab(record.TabID) == nullptr &&
                        leaf->GetTabs()->FindTab(record.TabID) == nullptr &&
                        entry.Content != nullptr &&
                        entry.Content->GetParent() == nullptr &&
                        entry.Content->GetContext() == nullptr)
                    {
                        // AddTabはScopeを受け取るため、事前に移動先Modelを検証します。
                        // 正常系ではContentを破棄せず元のDock Tabとして復元します。
                        restored = record.Dock->AddTab(record.LeafID, record.TabID,
                            record.Title, std::move(entry.Content), record.Closable);
                    }
                }
            }
        }
        if (restored == false && entry.Content != nullptr)
        {
            entry.Content->SetVisible(true);
            m_UIContext.AddRootChild(std::move(entry.Content));
        }
    }
}

void Application::FlushPendingUIDetaches()
{
    FlushPendingClosedUIChildren();
    // Callbackから次の予約が追加されても反復中のvectorを変更しないよう入れ替えます。
    std::vector<PendingUIDetach> pending;
    pending.swap(m_PendingUIDetaches);
    // Dock自体が予約後に破棄される可能性があるため、ポインタを逆参照する前に
    // Source Rootの生存Treeを探索します。Callbackから追加された予約は次Frameへ送ります。
    std::vector<PendingDockTabDetach> dockPending;
    dockPending.swap(m_PendingDockTabDetaches);
    for (PendingDockTabDetach& request : dockPending)
    {
        WindowID result = 0;
        UIContext* source = GetWindowUIContext(request.SourceID);
        if (source != nullptr && source->IsFrameActive() == false &&
            m_WindowManager.IsWindowClosePending(request.SourceID) == false)
        {
            const auto isAlive = [&](const auto& self, const UIElement& parent) -> bool
            {
                for (const auto& child : parent.GetChildren())
                {
                    if (child.get() == request.Dock)
                    {
                        return true;
                    }
                    if (self(self, *child) == true)
                    {
                        return true;
                    }
                }
                return false;
            };
            if (isAlive(isAlive, source->GetRootElement()) == true)
            {
                result = DetachDockTabToNewWindow(request.SourceID, *request.Dock,
                    request.LeafID, request.TabID, request.Specification);
            }
        }
        if (request.OnCompleted)
        {
            request.OnCompleted(result);
        }
    }
    // 補助Windowの入力Callbackから予約された復帰も、UI Frame終了後にだけ移譲します。
    std::vector<PendingUIAttach> attaches;
    attaches.swap(m_PendingUIAttaches);
    for (const PendingUIAttach& request : attaches)
    {
        UIContext* source = GetWindowUIContext(request.SourceID);
        if (source == nullptr || source->IsFrameActive() == true ||
            m_WindowManager.IsWindowClosePending(request.SourceID) == true)
        {
            continue;
        }
        for (const auto& child : source->GetRootElement().GetChildren())
        {
            if (child.get() != request.Child)
            {
                continue;
            }
            if (TransferUIRootChild(request.SourceID, m_MainWindowID, request.Child) == true)
            {
                // 新しいRootに所有権が移った後だけPointerを使用します。
                const math::Vec2 size = request.Child->GetSize();
                const math::Vec2 viewport = m_UIContext.GetViewportSize();
                // Main側でタイトルバーが掴める範囲を確保しつつ、Drop位置を維持します。
                request.Child->SetPosition(math::Vec2(
                    std::clamp(request.MainLocalDropPosition.x - size.x * 0.5f,
                        0.0f, std::max(0.0f, viewport.x - 48.0f)),
                    std::clamp(request.MainLocalDropPosition.y - 14.0f,
                        0.0f, std::max(0.0f, viewport.y - 28.0f))));
                BindUIWindowViewportTransfer(m_MainWindowID, *request.Child);
                // 他のRoot Childが残る補助Windowは閉じず、残ったUIの所有権を維持します。
                // CloseCleanupが残りのChildをMainへ移動してしまう副作用も避けます。
                // UIContextのRootには内部Popup Layerが常に1つ存在します。
                // 通常Childが残らず内部Layerだけになった場合に限りCloseします。
                if (source->GetRootElement().GetChildren().size() == 1u)
                {
                    m_WindowManager.RequestWindowClose(request.SourceID);
                }
            }
            break;
        }
    }
    for (PendingUIDetach& request : pending)
    {
        WindowID result = 0;
        UIContext* source = GetWindowUIContext(request.SourceID);
        if (source != nullptr && source->IsFrameActive() == false &&
            m_WindowManager.IsWindowClosePending(request.SourceID) == false)
        {
            // 予約から実行までにWidgetが削除されていてもdangling pointerを逆参照しません。
            for (const auto& item : source->GetRootElement().GetChildren())
            {
                if (item.get() == request.Child)
                {
                    result = DetachUIRootChildToNewWindow(
                        request.SourceID, request.Child, request.Specification);
                    break;
                }
            }
        }
        if (request.OnCompleted)
        {
            request.OnCompleted(result);
        }
    }
}

void Application::CompleteReleasedUIWindowDrags()
{
    if (m_RavenUIEnabled == false)
    {
        return;
    }
    // GLFWではWindow外でMouse Upが配送されない環境があります。
    // 通常EventでCaptureが解除されていれば何もせず、残留したUIWindow操作だけを補完します。
    const auto complete = [this](WindowID id, UIContext& ui)
    {
        UIWindow* logicalWindow = dynamic_cast<UIWindow*>(ui.GetMouseCaptureElement());
        if (logicalWindow == nullptr ||
            (logicalWindow->IsMoving() == false && logicalWindow->IsResizing() == false))
        {
            return;
        }
        Window* window = m_WindowManager.GetWindow(id);
        if (window == nullptr || m_WindowManager.IsWindowClosePending(id) == true)
        {
            return;
        }
        GLFWwindow* native = static_cast<GLFWwindow*>(window->GetNativeWindow());
        if (native == nullptr || glfwGetMouseButton(native, GLFW_MOUSE_BUTTON_LEFT) != GLFW_RELEASE)
        {
            return;
        }
        double x = 0.0;
        double y = 0.0;
        glfwGetCursorPos(native, &x, &y);
        // Widgetへ通常のUpを配送し、Capture解除と移譲要求を一つの経路に統一します。
        ui.RouteMouseUp(math::Vec2(static_cast<float>(x), static_cast<float>(y)),
            UIMouseButton::Left);
    };
    complete(m_MainWindowID, m_UIContext);
    for (const auto& entry : m_AuxiliaryUIContexts)
    {
        complete(entry.first, *entry.second);
    }
}

bool Application::BindUIWindowViewportTransfer(WindowID sourceID, UIWindow& window)
{
    UIContext* source = GetWindowUIContext(sourceID);
    if (source == nullptr || window.GetParent() != &source->GetRootElement())
    {
        return false;
    }

    // CallbackはUIWindowの入力配送中に呼ばれるため、Treeの所有権をその場で変更しません。
    // 既存のRequestDetachUIRootChildToNewWindowが重複予約と生存確認を担当します。
    window.SetOnViewportTransferRequested([this, sourceID](
        UIWindow* logicalWindow, const math::Vec2& releasePosition)
        {
            if (logicalWindow == nullptr)
            {
                return;
            }
            Window* sourceWindow = m_WindowManager.GetWindow(sourceID);
            if (sourceWindow == nullptr)
            {
                return;
            }
            const math::Vec2 size = logicalWindow->GetSize();
            WindowSpecification specification(
                logicalWindow->GetTitle().empty() == true
                    ? "Raven UI Window" : logicalWindow->GetTitle(),
                static_cast<unsigned int>(std::max(320.0f, size.x)),
                static_cast<unsigned int>(std::max(240.0f, size.y)),
                sourceWindow->GetBackend());
            // 新しいOS Window内では論理Windowの座標原点を戻し、
            // 元Viewportの画面座標を補助Windowへ持ち越さないようにします。
            if (sourceID != m_MainWindowID)
            {
                // GLFWのWindow座標はClient Area左上のScreen座標です。
                // 補助Windowの外なら無条件に戻すのではなく、MainのClient Areaへ
                // ドロップされた場合だけMain Rootへの移譲を予約します。
                GLFWwindow* sourceNative =
                    static_cast<GLFWwindow*>(sourceWindow->GetNativeWindow());
                GLFWwindow* mainNative =
                    static_cast<GLFWwindow*>(m_Window->GetNativeWindow());
                if (sourceNative == nullptr || mainNative == nullptr)
                {
                    return;
                }
                int sourceX = 0;
                int sourceY = 0;
                int mainX = 0;
                int mainY = 0;
                glfwGetWindowPos(sourceNative, &sourceX, &sourceY);
                glfwGetWindowPos(mainNative, &mainX, &mainY);
                const math::Vec2 mainLocalDrop(
                    static_cast<float>(sourceX - mainX) + releasePosition.x,
                    static_cast<float>(sourceY - mainY) + releasePosition.y);
                if (mainLocalDrop.x >= 0.0f && mainLocalDrop.y >= 0.0f &&
                    mainLocalDrop.x < static_cast<float>(m_Window->GetWidth()) &&
                    mainLocalDrop.y < static_cast<float>(m_Window->GetHeight()))
                {
                    RequestAttachUIWindowToMain(sourceID, logicalWindow, mainLocalDrop);
                }
                return;
            }
            RequestDetachUIRootChildToNewWindow(
                sourceID, logicalWindow, specification,
                [this, logicalWindow](WindowID destinationID)
                {
                    // 失敗時には予約後にWidgetが削除されている可能性があるため、
                    // Pointerを逆参照しません。成功時だけ移譲先Rootの生存確認を行います。
                    UIContext* destination = GetWindowUIContext(destinationID);
                    if (destination == nullptr)
                    {
                        return;
                    }
                    for (const auto& child : destination->GetRootElement().GetChildren())
                    {
                        if (child.get() == logicalWindow)
                        {
                            logicalWindow->SetPosition(math::Vec2(0.0f, 0.0f));
                            // 移譲後は補助Window IDで再Bindし、Mainへの復帰要求を受け付けます。
                            BindUIWindowViewportTransfer(destinationID, *logicalWindow);
                            break;
                        }
                    }
                });
        });
    return true;
}

bool Application::RequestAttachUIWindowToMain(WindowID sourceID, UIWindow* window,
    const math::Vec2& mainLocalDropPosition)
{
    UIContext* source = GetWindowUIContext(sourceID);
    if (sourceID == m_MainWindowID || source == nullptr || window == nullptr ||
        m_WindowManager.IsWindowClosePending(sourceID) == true)
    {
        return false;
    }
    bool found = false;
    for (const auto& child : source->GetRootElement().GetChildren())
    {
        if (child.get() == window)
        {
            found = true;
            break;
        }
    }
    if (found == false)
    {
        return false;
    }
    for (const PendingUIAttach& pending : m_PendingUIAttaches)
    {
        if (pending.SourceID == sourceID && pending.Child == window)
        {
            return false;
        }
    }
    m_PendingUIAttaches.push_back(PendingUIAttach{ sourceID, window, mainLocalDropPosition });
    return true;
}

UIContext* Application::GetWindowUIContext(WindowID id)
{
    if (id == m_MainWindowID)
    {
        return &m_UIContext;
    }
    const auto it = m_AuxiliaryUIContexts.find(id);
    return it != m_AuxiliaryUIContexts.end() ? it->second.get() : nullptr;
}

bool Application::TransferUIRootChild(
    WindowID sourceID, WindowID destinationID, UIElement* child)
{
    if (m_RavenUIEnabled == false || sourceID == destinationID || child == nullptr ||
        m_WindowManager.IsWindowClosePending(sourceID) == true ||
        m_WindowManager.IsWindowClosePending(destinationID) == true)
    {
        return false;
    }
    UIContext* source = GetWindowUIContext(sourceID);
    UIContext* destination = GetWindowUIContext(destinationID);
    if (source == nullptr || destination == nullptr)
    {
        return false;
    }
    return source->TransferRootChildTo(*destination, child);
}

void Application::UpdateLoadingScreen()
{
    UIScreen* top = m_UINavigationManager.GetTopScreen();
    LoadingScreen* loadingScreen = dynamic_cast<LoadingScreen*>(top);

    if (m_SceneTransitionController.IsLoading() == true)
    {
        if (loadingScreen == nullptr)
        {
            auto screen = CreateScope<LoadingScreen>(m_RuntimeUIFont);
            loadingScreen = screen.get();
            if (m_UINavigationManager.PushScreen(std::move(screen)) == false)
            {
                return;
            }
        }

        loadingScreen->SetMessage("Loading...");
        loadingScreen->SetProgress(m_SceneTransitionController.GetLoadingProgress());
        return;
    }

    // Async Preparation失敗時はFadeInが終わるまでError状態を残し、
    // 旧Sceneへ戻ったことが視覚的に分かるようにします。
    if (loadingScreen != nullptr
        && m_SceneTransitionController.IsTransitioning() == true
        && m_SceneTransitionController.DidLastAsyncLoadSucceed() == false)
    {
        const SceneLoadError error = m_SceneTransitionController.GetLastLoadError();
        if (error == SceneLoadError::Cancelled)
        {
            loadingScreen->SetLoadError("Scene loading cancelled.");
        }
        else if (error == SceneLoadError::FinalizeFailed
            || error == SceneLoadError::FinalizeException)
        {
            loadingScreen->SetLoadError("Asset finalize failed.");
        }
        else if (error == SceneLoadError::SceneCreationFailed
            || error == SceneLoadError::SceneCreationException)
        {
            loadingScreen->SetLoadError("Scene creation failed.");
        }
        else
        {
            loadingScreen->SetLoadError("Scene preparation failed.");
        }
        return;
    }

    if (loadingScreen != nullptr)
    {
        m_UINavigationManager.PopScreen();
    }
}

void Application::PushLayer(Layer* layer)
{
}

void Application::PushLayer(Scope<Layer> layer)
{
    if (layer == nullptr)
    {
        return;
    }
    if (m_Window == nullptr ||
        layer->SupportsBackend(m_Window->GetBackend()) == false)
    {
        // Backend固有Legacy Layerを未対応BackendでAttachすると、
        // OnAttach中にOpenGL Resourceを生成してしまうため登録前に除外します。
        return;
    }

    // Layerは登録された時点で利用可能な状態にします。
    // OnAttach()後に所有権をm_Layersへ移すことで、以降のUpdate/Render/Eventを
    // Applicationが一貫して管理します。
    layer->OnAttach();
    m_Layers.push_back(std::move(layer));
}

void Application::SetScene(Scope<Scene> scene)
{
    // 起動時などFrame処理外の即時切り替えはSceneManagerへ委譲します。
    m_SceneManager.SetScene(std::move(scene));

    if (m_ExplicitSceneRuntime != nullptr && PrepareAllScenesForExplicitRuntime() == false)
    {
        // Explicit Device用Mesh構築に失敗したSceneでFrameを開始しません。
        m_Running = false;
    }
}

void Application::RequestSceneChange(Scope<Scene> scene)
{
    // Update / Event / UI callbackから現在Sceneを直接破棄しないよう、
    // 所有権だけを予約し、Present完了後の安全なFrame境界で反映します。
    m_SceneManager.RequestSceneChange(std::move(scene));
}

void Application::SetPersistentScene(Scope<Scene> scene)
{
    m_SceneManager.SetPersistentScene(std::move(scene));
    if (m_ExplicitSceneRuntime != nullptr && PrepareAllScenesForExplicitRuntime() == false)
    {
        m_Running = false;
    }
}

void Application::RequestPersistentSceneChange(Scope<Scene> scene)
{
    m_SceneManager.RequestPersistentSceneChange(std::move(scene));
}

SceneInstanceID Application::LoadSceneAdditive(Scope<Scene> scene)
{
    return m_SceneManager.LoadSceneAdditive(std::move(scene));
}

SceneInstanceID Application::LoadSceneAdditive(const std::string& sceneID)
{
    Scope<Scene> scene = m_SceneFactory.Create(sceneID);
    if (scene == nullptr)
    {
        return InvalidSceneInstanceID;
    }
    return LoadSceneAdditive(std::move(scene));
}

bool Application::UnloadScene(SceneInstanceID sceneID)
{
    return m_SceneManager.UnloadScene(sceneID);
}

bool Application::SupportsExplicitEditorViewportRendering() const
{
    return m_ExplicitSceneRuntime != nullptr &&
        m_ExplicitSceneRuntime->SupportsOffscreenSceneRendering() == true;
}

Ref<RHIOffscreenRenderTarget>
Application::CreateEditorViewportRenderTarget(
    const RHIOffscreenRenderTargetSpecification& specification)
{
    if (m_ExplicitSceneRuntime == nullptr)
    {
        // OpenGLのDeviceはRenderCommandが所有します。未初期化または未対応ならnullptrです。
        RHIDevice* device = RenderCommand::GetDevice();
        return device != nullptr ? device->CreateOffscreenRenderTarget(specification) : nullptr;
    }
    if (SupportsExplicitEditorViewportRendering() == false)
    {
        return nullptr;
    }
    return m_ExplicitSceneRuntime->CreateOffscreenRenderTarget(specification);
}

bool Application::CaptureExplicitMainSceneFrame()
{
    return SupportsExplicitEditorViewportRendering() == true &&
        m_ExplicitSceneRuntime->CaptureMainSceneFrame() == true;
}

bool Application::CaptureExplicitEditorViewportFrame(
    const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID)
{
    return SupportsExplicitEditorViewportRendering() == true &&
        renderTarget != nullptr &&
        m_ExplicitSceneRuntime->CaptureOffscreenSceneFrame(renderTarget, selectedEntityID) == true;
}

bool Application::PrepareAllScenesForExplicitRuntime()
{
    if (m_ExplicitSceneRuntime == nullptr)
    {
        return true;
    }

    bool prepared = true;
    m_SceneManager.ForEachScene(
        [this, &prepared](const SceneInstanceView& instance)
        {
            if (prepared == true && instance.ScenePointer != nullptr)
            {
                prepared = m_ExplicitSceneRuntime->PrepareScene(*instance.ScenePointer);
            }
        });
    return prepared;
}

bool Application::RequestSceneTransition(
    Scope<Scene> scene, const SceneTransitionSpecification& specification)
{
    return m_SceneTransitionController.RequestTransition(std::move(scene), specification);
}

bool Application::RegisterScene(const std::string& sceneID, SceneFactoryFunction factory)
{
    return m_SceneFactory.Register(sceneID, std::move(factory));
}

bool Application::RequestSceneChange(const std::string& sceneID)
{
    Scope<Scene> scene = m_SceneFactory.Create(sceneID);
    if (scene == nullptr)
    {
        return false;
    }

    RequestSceneChange(std::move(scene));
    return true;
}

bool Application::RequestSceneTransition(
    const std::string& sceneID, const SceneTransitionSpecification& specification)
{
    Scope<Scene> scene = m_SceneFactory.Create(sceneID);
    if (scene == nullptr)
    {
        return false;
    }

    return RequestSceneTransition(std::move(scene), specification);
}

bool Application::RequestAsyncSceneTransition(
    const std::string& sceneID,
    SceneAsyncPreparation preparation,
    const SceneTransitionSpecification& specification)
{
    return RequestAsyncSceneTransition(
        sceneID, std::move(preparation), SceneMainThreadFinalize{}, specification);
}

bool Application::RequestAsyncSceneTransition(
    const std::string& sceneID,
    SceneAsyncPreparation preparation,
    SceneMainThreadFinalize finalize,
    const SceneTransitionSpecification& specification)
{
    if (m_SceneFactory.Contains(sceneID) == false || preparation == nullptr)
    {
        return false;
    }

    // SceneFactory::Create()はWorkerへ渡しません。
    // Renderer / Physics / ECSを触る可能性があるScene constructorをApplication Threadに固定します。
    SceneCreationFunction sceneCreation = [this, sceneID]()
        {
            return m_SceneFactory.Create(sceneID);
        };

    return m_SceneTransitionController.RequestAsyncTransition(
        std::move(preparation), std::move(finalize), std::move(sceneCreation), specification);
}


bool Application::RequestAsyncSceneTransition(
    SceneAsyncPreparation preparation,
    SceneMainThreadFinalize finalize,
    SceneCreationFunction sceneCreation,
    const SceneTransitionSpecification& specification)
{
    if (preparation == nullptr || sceneCreation == nullptr)
    {
        return false;
    }

    // Preparation結果をcaptureしたFactoryでもScene生成自体はApplication Threadで実行します。
    return m_SceneTransitionController.RequestAsyncTransition(
        std::move(preparation), std::move(finalize), std::move(sceneCreation), specification);
}

RHIFrameResult Application::ExecuteExplicitSceneFrame(
    RHISceneFrameLifecycle& frame,
    const std::function<bool()>& prepare,
    const std::function<RHIFrameResult()>& drawPrepared)
{
    // Descriptorの更新はGPU Frame中に行わず、Acquire前に必ず完了させます。
    if (prepare == nullptr || drawPrepared == nullptr || prepare() == false)
    {
        return RHIFrameResult::FatalError;
    }
    const RHIFrameResult begin = frame.BeginFrame();
    if (begin != RHIFrameResult::Success)
    {
        // ResizeRequired時は描画せず、呼び出し元がSwapChainとPipelineを再生成します。
        return begin;
    }
    return drawPrepared();
}

bool Application::HandleExplicitSceneFrameResult(RHIFrameResult result,
    uint32_t width, uint32_t height, const ExplicitSceneCallbacks& callbacks)
{
    if (result == RHIFrameResult::Success)
    {
        return true;
    }

    // Prepare/Acquire/Drawが失敗した時点で、GPU Frameが参照する
    // Scene Snapshotを解放します。Resizeでも同じ順序を必須とします。
    if (callbacks.DiscardPrepared != nullptr)
    {
        callbacks.DiscardPrepared();
    }
    if (result == RHIFrameResult::ResizeRequired)
    {
        // Surfaceの変更は寸法が同じでも発生するため、強制再生成します。
        return callbacks.Resize != nullptr &&
            callbacks.Resize(width, height, true);
    }
    return false;
}

bool Application::HandleExplicitSceneResizeResult(bool resized,
    const ExplicitSceneCallbacks& callbacks)
{
    if (resized == true)
    {
        return true;
    }

    // Window通知によるResizeもAcquire失敗と同様にSnapshotを残しません。
    // Runtimeの部分的なSwapChain再生成失敗後は再描画せず所有元が終了します。
    if (callbacks.DiscardPrepared != nullptr)
    {
        callbacks.DiscardPrepared();
    }
    return false;
}

int Application::RunExplicitScene(Window& window, RHISceneFrameLifecycle& frame,
    const ExplicitSceneCallbacks& callbacks)
{
    GLFWwindow* native = static_cast<GLFWwindow*>(window.GetNativeWindow());
    if (native == nullptr || callbacks.OnScene == nullptr ||
        callbacks.Resize == nullptr || callbacks.Prepare == nullptr ||
        callbacks.DrawPrepared == nullptr || callbacks.DiscardPrepared == nullptr)
    {
        return 1;
    }

    // Explicit Sceneが所有するWindowからScene/LayerへEventを配送します。
    // 通常ApplicationのUI/Editor Event経路はこの独立Runnerへ持ち込みません。
    // WindowがRunnerより長生きする借用呼び出しでも、終了時にHookの参照を残しません。
    struct EventCallbackReset
    {
        Window& Target;
        ~EventCallbackReset()
        {
            Target.SetEventCallback([](Event&) {});
        }
    };
    const EventCallbackReset resetEventCallback{window};
    const auto onEvent = callbacks.OnEvent;
    window.SetEventCallback([onEvent](Event& event)
    {
        if (onEvent != nullptr)
        {
            onEvent(event);
        }
    });

    // OpenGL EditorのLayer/UI/Legacy CommandはExplicit Contextへ流さず、
    // Scene Queueと共通Frame境界だけを使用します。
    uint32_t previousWidth = 0;
    uint32_t previousHeight = 0;
    double previousTime = glfwGetTime();
    while (glfwWindowShouldClose(native) == GLFW_FALSE)
    {
        window.PollEvents();
        // Close通知を受けたFrameではScene更新やGPU Frame開始を行いません。
        // WindowClose Eventの配送はPollEvents中に完了しています。
        if (glfwWindowShouldClose(native) == GLFW_TRUE)
        {
            break;
        }
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(native, &width, &height);
        if (width <= 0 || height <= 0)
        {
            glfwWaitEvents();
            // 待機中にCloseされても次のLoopで描画せず終了します。
            // 最小化・復帰中の待機時間をSceneの更新dtへ加算しません。
            previousTime = glfwGetTime();
            continue;
        }
        const uint32_t targetWidth = static_cast<uint32_t>(width);
        const uint32_t targetHeight = static_cast<uint32_t>(height);
        if (previousWidth != targetWidth || previousHeight != targetHeight)
        {
            if (HandleExplicitSceneResizeResult(
                callbacks.Resize(targetWidth, targetHeight, false), callbacks) == false)
            {
                return 1;
            }
            previousWidth = targetWidth;
            previousHeight = targetHeight;
        }

        const double currentTime = glfwGetTime();
        // 通常Applicationと同じ上限を適用し、Debugger停止やWindow移動後の
        // 大きなdtがAnimation/Physicsへ一度に流れ込むことを防ぎます。
        const float frameDeltaTime = CalculateFrameDeltaTime(currentTime, previousTime);

        Renderer::BeginFrame();
        RendererFrameDiagnostics frameDiagnostics;
        Renderer::SetFrameViewport(
            window.GetFramebufferWidth(), window.GetFramebufferHeight());
        if (callbacks.OnUpdate != nullptr)
        {
            callbacks.OnUpdate(frameDeltaTime);
        }
        callbacks.OnScene();
        const RHIFrameResult result = ExecuteExplicitSceneFrame(
            frame, callbacks.Prepare, callbacks.DrawPrepared);
        if (HandleExplicitSceneFrameResult(
            result, targetWidth, targetHeight, callbacks) == false)
        {
            return 1;
        }
    }
    return 0;
}

void Application::Run()
{
    // Frame境界はConstructorでWindowと共に確定済みです。
    // 初期化失敗時にはScene / Layerを実行しません。
    if (m_Running == false || m_SceneFrame == nullptr)
    {
        m_Running = false;
        return;
    }
    double previousTime = glfwGetTime();

    uint32_t explicitWidth = m_Window->GetFramebufferWidth();
    uint32_t explicitHeight = m_Window->GetFramebufferHeight();
    OpenGLFrameTimer openGLFrameTimer(m_Window->GetBackend() == RHIBackend::OpenGL
        ? static_cast<GLFWwindow*>(m_Window->GetNativeWindow()) : nullptr);
    while (m_Running)
    {
        const uint32_t width = m_Window->GetFramebufferWidth();
        const uint32_t height = m_Window->GetFramebufferHeight();
        if (width == 0 || height == 0 || m_Window->GetState() == WindowState::Minimized)
        {
            // Mainが描画不能な間はBackend共通でScene/UI/補助Windowの更新を休止します。
            // 0寸法でSwapChainを作り直さず、復帰/CloseのEventを待ちます。
            // OpenGLへ0寸法を渡すとFrame開始がFatalになるため、Safety Checkより前で待ちます。
            // 完成済みUI Frameの連番は進めず、待機を0時間の描画サンプルにも数えません。
            m_WindowManager.PollEvents();
            if (m_Running == true)
            {
                glfwWaitEventsTimeout(0.05);
            }
            // 復帰までの時間がPhysics/Animationへ一度に流れないよう時計を合わせます。
            // Poll/Wait中のCloseは次のLoop条件で終了し、GPU Frameを開始しません。
            previousTime = glfwGetTime();
            continue;
        }
        if (m_ExplicitSceneRuntime != nullptr)
        {
            if (width != explicitWidth || height != explicitHeight)
            {
                // DX12のAcquireやVulkanのSuboptimal Acquireは旧寸法でも成功するため、
                // 新Viewportを旧SwapChainへ記録する前に実Pixel寸法を一致させます。
                // 旧ImageのGPU完了待機とRenderPass/PSO再生成はRuntimeへ委譲します。
                m_ExplicitSceneRuntime->DiscardPreparedFrame();
                if (m_ExplicitSceneRuntime->Resize(width, height) == false)
                {
                    m_Running = false;
                    break;
                }
                explicitWidth = width;
                explicitHeight = height;
            }
        }
        // 現段階ではEscapeをApplication終了入力として扱います。
        // EditorのShortcut/Input routingが増えた段階では、入力責務を再整理する余地があります。
        if (Input::IsKeyPressed(Key::Escape))
        {
            m_Running = false;
        }

        // ====================================================================
        // Frame timing
        // ====================================================================
        const double currentTime = glfwGetTime();
        // 通常/Explicitの両経路で同じdt上限と巻き戻り保護を適用します。
        const float frameDeltaTime = CalculateFrameDeltaTime(currentTime, previousTime);

        // AudioはPrimary Scene交換から独立したApplication Lifetimeで進めます。
        m_AudioService.Update(frameDeltaTime);

        // Scene Transitionの時間はScene Updateより前に進めます。
        // FadeOut完了時もSceneManagerへ予約するだけなので、現在FrameのScene寿命は維持されます。
        m_SceneTransitionController.Update(frameDeltaTime);
        UpdateLoadingScreen();
        // 最前面のMenuだけへ配送し、非アクティブ中とScene遷移中は保持入力を破棄します。
        if (auto* screen = m_UINavigationManager.GetTopScreen(); screen != nullptr)
        {
            GamepadState state{};
            auto* native = static_cast<GLFWwindow*>(m_Window->GetNativeWindow());
            const bool active = m_RavenUIEnabled && m_SceneTransitionController.BlocksInput() == false &&
                native != nullptr && glfwGetWindowAttrib(native, GLFW_FOCUSED) == GLFW_TRUE;
            screen->UpdateGamepad(active && Input::GetGamepadState(0, state) ? &state : nullptr);
        }

        // ====================================================================
        // Renderer statistics frame boundary
        // ====================================================================
        // Renderer統計はApplication frame単位で集計します。
        // CPUProfilerもRenderer::BeginFrame()と同じ境界で、次frame開始時に直前frameを確定します。
        // Scene描画より前にResetすることで、Scene本体だけでなくPhysics / Animation Debug Overlayや
        // 後続Layerが発行した描画命令も同じframeのStatisticsとして集計できます。
        if (m_ExplicitSceneRuntime == nullptr)
        {
            if (m_SceneFrame->BeginFrame() != RHIFrameResult::Success)
            {
                m_Running = false;
                break;
            }
        }
        Renderer::BeginFrame();
        RendererFrameDiagnostics frameDiagnostics;

        // Main Contextの描画命令を挟みます。補助WindowやPresentは計測境界の外です。
        // Timestamp間にはCPUから次の命令を待つGPUの空き時間も含まれ得ます。
        openGLFrameTimer.Begin();

        // ====================================================================
        // Raven UI frame begin
        // ====================================================================
        // DrawListはRetained UI Treeとは別に毎frame再構築します。
        // BeginFrameをScene / Layer処理より前に置くことで、Runtime LayerとEditor Layerのどちらからも
        // GetUIContext().GetDrawList()へ描画要求を追加できる共通frame境界になります。
        // 現在はUIContextがRoot UIElementを所有しているため、通常WidgetはDrawListへ直接書かず、
        // Root以下のRetained Treeを更新します。EndFrame()時にTreeからDrawListへ自動展開されます。
        if (m_RavenUIEnabled == true)
        {
            // Immediate宣言はUIContext::BeginFrameより前に完了させます。
            // SceneGame以外へ切り替わったFrameは空宣言で旧Panelを掃除します。
            if (m_ImmediateUI.BeginFrame() == true)
            {
                SceneGame* game = dynamic_cast<SceneGame*>(m_SceneManager.GetActiveScene());
                if (m_PhysicsDebugImmediatePanelEnabled == true && game != nullptr)
                {
                    ph::DrawPhysicsDebugImmediatePanel(m_ImmediateUI,
                        game->GetPhysicsDebugSettings(),
                        m_PhysicsDebugImmediateFont != nullptr ? m_PhysicsDebugImmediateFont : m_RuntimeUIFont,
                        math::Vec2(24.0f, 300.0f), game->GetSDFDebugStatus());
                    const auto* pMonitor = game->GetPhysicsSimulationWorld().GetConservationMonitor();
                    if (pMonitor != nullptr)
                    {
                        const auto* pReport = pMonitor->GetReport(*game);
                        ph::DrawConservationDebugPanel(m_ImmediateUI, pReport,
                            m_PhysicsDebugImmediateFont != nullptr ? m_PhysicsDebugImmediateFont : m_RuntimeUIFont,
                            math::Vec2(24.0f, 24.0f));
                        if (pReport != nullptr)
                        {
                            ph::RecordConservationCounters(*pReport);
                        }
                    }
                }
                if (m_ImmediateUI.EndFrame() == false)
                {
                    m_ImmediateUI.AbortFrame();
                }
            }
        }

        if (m_RavenUIEnabled == true)
        {
            // GLFWのContent ScaleはWindowごとに変化します。毎frame同期することで
            // Resizeを伴わないMonitor移動も取りこぼさず、既存の論理座標は維持します。
            // Monitor移動時はDPI・Window論理サイズ・Framebuffer実Pixel数を同じFrameで同期します。
            // GLFWのMouse座標は論理座標のままUIContextへ配送します。
            m_UIContext.BeginFrame(math::Vec2(
                static_cast<float>(m_Window->GetWidth()),
                static_cast<float>(m_Window->GetHeight())),
                math::Vec2(static_cast<float>(m_Window->GetFramebufferWidth()),
                    static_cast<float>(m_Window->GetFramebufferHeight())),
                m_Window->GetContentScaleX(), m_Window->GetContentScaleY());
        }

        // ====================================================================
        // Runtime Scene
        // ====================================================================
        // Sceneはゲーム側のUpdate / Renderを担当します。
        // Editor処理はここへ混ぜず、後続のLayer更新へ分離します。
        // Persistentは共有状態を先に更新し、AdditiveはPrimaryより後に重ねます。
        // Scene変更要求はFrame末尾まで予約状態なので、この走査中のPointerは安定しています。
        m_SceneManager.ForEachScene(
            [frameDeltaTime](const SceneInstanceView& instance)
            {
                if (instance.ScenePointer != nullptr)
                {
                    {
                        Diagnostics::TraceScope trace("Application.SceneUpdate", Diagnostics::DiagnosticCategory::RHI);
                        instance.ScenePointer->OnUpdate(frameDeltaTime);
                    }
                    Diagnostics::TraceScope trace("Application.SceneRender", Diagnostics::DiagnosticCategory::RHI);
                    instance.ScenePointer->OnRender();
                }
            });

        // ====================================================================
        // Application Layers
        // ====================================================================
        // EditorLayerを含む通常LayerのRuntime更新・描画です。
        // OnRender()では通常Rendererを利用した
        // Editor用debug primitiveや将来のGizmo描画などを扱えます。
        for (auto& layer : m_Layers)
        {
            if (layer != nullptr)
            {
                {
                    Diagnostics::TraceScope trace("Application.LayerUpdate", Diagnostics::DiagnosticCategory::RHI);
                    layer->OnUpdate(frameDeltaTime);
                }
                Diagnostics::TraceScope trace("Application.LayerRender", Diagnostics::DiagnosticCategory::RHI);
                layer->OnRender();
            }
        }

        // ====================================================================
        // Raven UI frame end / overlay rendering
        // ====================================================================
        // Raven UIはSceneとLayerの描画後に重ねます。
        // 将来Game UI用Contextを分離した段階では、Game View用RenderTargetへ
        // 別Contextを描くことでEditor UIとの描画順も明確に分離します。
        if (m_RavenUIEnabled == true)
        {
            Diagnostics::TraceScope trace("Application.MainUIRender", Diagnostics::DiagnosticCategory::RHI);
            auto uiAllocations = m_UIContext.MeasureAllocations();
            // 全Runtime/Layer描画後の値をRetained UIへ反映します。
            // OnUpdate中にStatisticsを取得すると後続LayerのDraw Callが欠落するため、
            // Snapshot更新専用HookはUIContext::EndFrame直前へ固定します。
            for (auto& layer : m_Layers)
            {
                if (layer != nullptr)
                {
                    layer->OnRavenUIRender(frameDeltaTime);
                }
            }

            // Scene Frame開始後かつUI Layout前の描画準備段階でFont Atlasをまとめて生成します。
            // DPI通知から直接GPU Textureを生成せず、同FrameのMeasure/Arrangeへ新Metricsを反映します。
            // UIが無効な場合はGPU生成・Tree走査とも実施しません。
            if (m_UIContext.GetPendingDPIFontCount() > 0u)
            {
                m_UIContext.RefreshPendingDPIFonts();
            }

            // Transition OverlayはUIContextのFrame Overlay Queueへ追加し、EndFrame内で
            // Retained Tree / Popup / Drag Previewより後へ合成します。GPU API固有処理はUIRendererへ委譲します。
            const float transitionAlpha = m_SceneTransitionController.GetOverlayAlpha();
            if (transitionAlpha > 0.0f)
            {
                const math::Vec2 viewportSize = m_UIContext.GetViewportSize();
                m_UIContext.AddFrameOverlayRect(
                    math::Vec2(0.0f, 0.0f),
                    viewportSize,
                    math::Vec4(0.0f, 0.0f, 0.0f, transitionAlpha));

                // Loading内容はRetained UIのLoadingScreenが担当します。
                // Transition OverlayはSceneを隠す暗幕だけに責務を限定します.
            }
            m_UIContext.EndFrame();
        }
        openGLFrameTimer.End();

        // Statistics更新後に前回の値Snapshotを置換します。描画しなかった補助Windowの
        // 古いFrameは追加せず、次Frameへ同じ値を繰り返し計上しません。
        m_CompletedUIFrameMetrics.Windows.clear();
        if (m_RavenUIEnabled == true)
        {
            m_CompletedUIFrameMetrics.FrameIndex = m_UIContext.GetLastFrameMetrics().FrameIndex;
            m_CompletedUIFrameMetrics.Windows.push_back(
                { m_MainWindowID, true, m_UIContext.GetLastFrameMetrics() });
        }

        bool explicitFrameReady = true;
        if (m_ExplicitSceneRuntime != nullptr)
        {
            // UIContext::EndFrameでRetained Tree -> DrawList変換が完了した後にSnapshotを渡します。
            // PrepareFrameはAcquire前にUI Buffer/Texture/Descriptorを準備し、
            // DrawPreparedFrameがScene -> Debug -> Raven UI -> End/Presentを一度だけ実行します。
            m_ExplicitSceneRuntime->SubmitUIFrame(
                m_UIContext.GetDrawList(),
                m_Window->GetFramebufferWidth(),
                m_Window->GetFramebufferHeight(), m_UIContext.GetViewportSize());

            const RHIFrameResult explicitResult = ExecuteExplicitSceneFrame(
                *m_SceneFrame,
                [this]() { return m_ExplicitSceneRuntime->PrepareFrame(); },
                [this]() { return m_ExplicitSceneRuntime->DrawPreparedFrame(); });

            if (explicitResult != RHIFrameResult::Success)
            {
                m_CompletedUIFrameMetrics.Windows.clear();
                m_ExplicitSceneRuntime->DiscardPreparedFrame();
                if (explicitResult != RHIFrameResult::ResizeRequired ||
                    m_ExplicitSceneRuntime->Resize(
                        m_Window->GetFramebufferWidth(),
                        m_Window->GetFramebufferHeight()) == false)
                {
                    m_Running = false;
                    break;
                }
                // Present後の再生成は、このFrameでEditorが渡したViewport Textureも無効化します。
                // 補助DrawListへ旧Textureを渡してFatal/Closeにせず、次FrameのEditor更新を待ちます。
                explicitFrameReady = false;
            }
        }

        // Layer更新中はMain UI FrameがActiveなのでTree移譲を行わず、ここで予約を処理します。
        // 補助Windowの描画反復前に生成を完了させ、unordered_mapの反復子無効化を防ぎます。
        FlushPendingUIDetaches();

        // 補助WindowのUIは専用GL Context/VAOとWindow別DPI・Framebufferで描画します。
        if (m_RavenUIEnabled == true &&
            m_Window->GetBackend() == RHIBackend::OpenGL)
        {
            for (const auto& item : m_AuxiliaryUIContexts)
            {
                UIContext* ui = item.second.get();
                bool drawn = false;
                const bool presented = m_WindowManager.RenderWindow(item.first, m_MainWindowID,
                    [this, ui, &drawn, windowID = item.first](Window& window)
                    {
                        drawn = true;
                        // 補助WindowのClearはWindow/Platform境界へ委譲し、
                        // ApplicationからOpenGL APIを直接呼びません。
                        if (window.ClearDefaultFramebuffer(
                            0.0f, 0.0f, 0.0f, 0.0f) == false)
                        {
                            return;
                        }
                        ui->BeginFrame(
                            math::Vec2(static_cast<float>(window.GetWidth()),
                                static_cast<float>(window.GetHeight())),
                            math::Vec2(static_cast<float>(window.GetFramebufferWidth()),
                                static_cast<float>(window.GetFramebufferHeight())),
                            window.GetContentScaleX(), window.GetContentScaleY());
                        auto uiAllocations = ui->MeasureAllocations();
                        if (ui->GetPendingDPIFontCount() > 0u)
                        {
                            ui->RefreshPendingDPIFonts();
                        }
                        const RHIDrawScope mainScope =
                            Renderer::SetStatisticsScope(RHIDrawScope::AuxiliaryWindow);
                        // UIの描画命令を、Main WindowではなくこのWindowのFrameへ記録します。
                        RHISceneFrameLifecycle* pMainFrame =
                            RenderCommand::SetSceneFrame(m_WindowManager.GetFrameLifecycle(windowID));
                        ui->EndFrame();
                        RenderCommand::SetSceneFrame(pMainFrame);
                        Renderer::SetStatisticsScope(mainScope);
                    });
                if (presented == true)
                {
                    m_CompletedUIFrameMetrics.Windows.push_back(
                        { item.first, false, ui->GetLastFrameMetrics() });
                }
                else if (drawn == true)
                {
                    // DX12/Vulkanと同じく、描画に失敗した補助Windowを閉じ、Tabを元へ戻します。
                    std::cerr << "[Raven UI] Auxiliary window rendering failed: " << item.first << '\n';
                    m_WindowManager.RequestWindowClose(item.first);
                }
            }
        }

        // Explicit BackendはMainのEnd/Present後、同一Queue上へ補助UIを投入します。
        // GL Contextを要求するWindowManager経路とは分け、最小化中は描画を待ちます。
        if (m_RavenUIEnabled == true && m_ExplicitSceneRuntime != nullptr && explicitFrameReady == true)
        {
            for (const auto& item : m_AuxiliaryUIContexts)
            {
                Window* window = m_WindowManager.GetWindow(item.first);
                if (window == nullptr || window->GetState() == WindowState::Minimized ||
                    window->GetFramebufferWidth() == 0 || window->GetFramebufferHeight() == 0 ||
                    m_WindowManager.IsWindowClosePending(item.first) == true)
                {
                    continue;
                }
                UIContext& ui = *item.second;
                ui.BeginFrame(math::Vec2(static_cast<float>(window->GetWidth()),
                    static_cast<float>(window->GetHeight())),
                    math::Vec2(static_cast<float>(window->GetFramebufferWidth()),
                        static_cast<float>(window->GetFramebufferHeight())),
                    window->GetContentScaleX(), window->GetContentScaleY());
                auto uiAllocations = ui.MeasureAllocations();
                if (ui.GetPendingDPIFontCount() > 0u)
                {
                    ui.RefreshPendingDPIFonts();
                }
                ui.EndFrame();
                const RHIFrameResult result = m_ExplicitSceneRuntime->RenderAuxiliaryUIWindow(
                    *window, ui.GetDrawList());
                if (result == RHIFrameResult::Success)
                {
                    m_CompletedUIFrameMetrics.Windows.push_back(
                        { item.first, false, ui.GetLastFrameMetrics() });
                }
                else if (result == RHIFrameResult::FatalError)
                {
                    // Resize待ちは完成Frameへ計上せず、次Frameへ回します。
                    // GPU失敗後に同じAllocatorを再利用せず、Close Cleanupで待機・Tab復帰します。
                    std::cerr << "[Raven UI] Auxiliary window rendering failed: " << item.first << '\n';
                    m_WindowManager.RequestWindowClose(item.first);
                }
            }
        }

        std::size_t completedElementCount = 0u;
        for (const auto& completed : m_CompletedUIFrameMetrics.Windows)
        {
            completedElementCount += completed.Metrics.ElementCount;
        }
        m_CompletedUIFrameMetrics.PeakElementCount = std::max(
            m_CompletedUIFrameMetrics.PeakElementCount, completedElementCount);

        // Scene / Layer / Raven UIの全描画が完了した後にPresentします。
        // イベント処理とPresentを分離し、OpenGLはApplication所有Lifecycle、
        // DX12/VulkanはExplicit Runtime内でEnd/Presentを一度だけ実行します。
        if (m_ExplicitSceneRuntime == nullptr)
        {
            if (m_SceneFrame->EndFrame() != RHIFrameResult::Success)
            {
                m_Running = false;
                break;
            }
        }

        // GLFWのProcess共通Event Queueを一度処理し、補助WindowのCloseも安全に確定します。
        {
            Diagnostics::TraceScope trace("Application.PollEvents", Diagnostics::DiagnosticCategory::RHI);
            m_WindowManager.PollEvents();
        }
        // Window外でMouse Upを取りこぼしても、次FrameへDrag/Captureを残しません。
        CompleteReleasedUIWindowDrags();

        if (m_ExplicitSceneRuntime == nullptr)
        {
            // Swap完了までのCPU時間です。VSyncやDriver側の待機を含み得ます。
            Diagnostics::TraceScope trace("Application.MainPresent", Diagnostics::DiagnosticCategory::RHI);
            if (m_SceneFrame->Present() != RHIFrameResult::Success)
            {
                m_Running = false;
                break;
            }
        }

        // Scene / Layer / UIの更新・描画とPresentがすべて完了した後だけ、
        // Callback中に予約されたScene切り替えを反映します。
        // 旧Sceneを参照する一時的なFrame処理が完了してから破棄することで、
        // Update/Event/UI callback自身の実行中に所有元が消えることを防ぎます。
        const bool primarySceneChanging = m_SceneManager.HasPendingSceneChange();
        if (primarySceneChanging == true)
        {
            Scene* oldScene = m_SceneManager.GetActiveScene();
            // 旧Sceneが生存している最後の安全境界で通知し、LayerがEntity/Registryを解除できるようにします。
            for (const Scope<Layer>& layer : m_Layers)
            {
                if (layer != nullptr)
                {
                    layer->OnActiveSceneChanging(oldScene);
                }
            }
        }

        if (m_SceneManager.FlushPendingSceneOperations() == true)
        {
            Scene* changedScene = m_SceneManager.GetActiveScene();
            if (m_ExplicitSceneRuntime != nullptr &&
                PrepareAllScenesForExplicitRuntime() == false)
            {
                m_Running = false;
                break;
            }
            // Scene交換完了後にApplication-owned Layerへ通知します。
            // 旧Sceneは既に破棄済みなので渡さず、新Active Sceneだけを公開してdangling参照を作りません。
            for (const Scope<Layer>& layer : m_Layers)
            {
                if (primarySceneChanging == true && layer != nullptr)
                {
                    layer->OnActiveSceneChanged(changedScene);
                }
            }
        }
    }
}

void Application::OnAuxiliaryUIEvent(WindowID id, Event& event)
{
    UIContext* ui = GetWindowUIContext(id);
    if (ui == nullptr)
    {
        return;
    }
    // Main Windowと同じく、Focus移動前のIME所有者を記録してOSの未確定変換を同期します。
    UIInputText* imeOwner = dynamic_cast<UIInputText*>(ui->GetFocusedElement());
    const bool imeWasActive = imeOwner != nullptr &&
        imeOwner->GetIMEComposition().IsActive() == true;
    // 補助Windowの入力はMain WindowのLayer/UIContextへ転送しません。
    if (event.GetEventType() == EventType::WindowFocusLost)
    {
        // 補助Window間のドラッグでは、Focus喪失がMouse Upより先に届く場合があります。
        // 左ボタンが押されている論理Window操作だけCaptureを保持し、
        // ボタン解放はCompleteReleasedUIWindowDragsで補完します。
        UIWindow* capturedWindow = dynamic_cast<UIWindow*>(ui->GetMouseCaptureElement());
        Window* sourceWindow = m_WindowManager.GetWindow(id);
        GLFWwindow* native = sourceWindow != nullptr
            ? static_cast<GLFWwindow*>(sourceWindow->GetNativeWindow()) : nullptr;
        const bool keepWindowDrag = capturedWindow != nullptr &&
            (capturedWindow->IsMoving() == true || capturedWindow->IsResizing() == true) &&
            native != nullptr &&
            glfwGetMouseButton(native, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        if (keepWindowDrag == false)
        {
            ui->CancelMouseCapture();
        }
        ui->ClearFocus();
    }
    else if (event.GetEventType() == EventType::IMEComposition)
    {
        IMECompositionEvent& ime = static_cast<IMECompositionEvent&>(event);
        UIIMEEvent input;
        switch (ime.GetCompositionType())
        {
        case IMECompositionEventType::Begin: input.Type = UIIMEEventType::Begin; break;
        case IMECompositionEventType::Update: input.Type = UIIMEEventType::Update; break;
        case IMECompositionEventType::Commit: input.Type = UIIMEEventType::Commit; break;
        case IMECompositionEventType::End: input.Type = UIIMEEventType::End; break;
        case IMECompositionEventType::Cancel: input.Type = UIIMEEventType::Cancel; break;
        default: return;
        }
        input.Text = ime.GetText();
        input.Cursor = ime.GetCursor();
        input.SelectionStart = ime.GetSelectionStart();
        input.SelectionEnd = ime.GetSelectionEnd();
        event.Handled = ui->RouteIMEEvent(input);
    }
    else if (event.GetEventType() == EventType::KeyPressed ||
        event.GetEventType() == EventType::KeyReleased)
    {
        KeyEvent& key = static_cast<KeyEvent&>(event);
        UIKeyEvent input;
        input.Key = ToUIKey(key.GetKeyCode());
        input.Pressed = event.GetEventType() == EventType::KeyPressed;
        input.Shift = (key.GetModifiers() & GLFW_MOD_SHIFT) != 0;
        input.Control = (key.GetModifiers() & GLFW_MOD_CONTROL) != 0;
        input.Super = (key.GetModifiers() & GLFW_MOD_SUPER) != 0;
        input.Repeat = input.Pressed == true &&
            static_cast<KeyPressedEvent&>(event).IsRepeat();
        input.Context = ui;
        event.Handled = RouteUIKeyEvent(*ui, input, m_Layers);
    }
    else if (event.GetEventType() == EventType::CharacterTyped)
    {
        event.Handled = ui->RouteCharacterEvent(
            static_cast<CharacterTypedEvent&>(event).GetCodepoint());
    }
    else if (event.GetEventType() == EventType::MouseMoved)
    {
        MouseMovedEvent& mouse = static_cast<MouseMovedEvent&>(event);
        event.Handled = ui->RouteMouseMove(math::Vec2(mouse.GetX(), mouse.GetY()));
    }
    else if (event.GetEventType() == EventType::MouseScrolled)
    {
        MouseScrolledEvent& mouse = static_cast<MouseScrolledEvent&>(event);
        event.Handled = ui->RouteMouseScroll(
            math::Vec2(mouse.GetX(), mouse.GetY()),
            math::Vec2(mouse.GetOffsetX(), mouse.GetOffsetY()));
    }
    else if (event.GetEventType() == EventType::MouseButtonPressed ||
        event.GetEventType() == EventType::MouseButtonReleased)
    {
        MouseButtonEvent& mouse = static_cast<MouseButtonEvent&>(event);
        UIMouseButton button = UIMouseButton::None;
        if (mouse.GetMouseButton() == GLFW_MOUSE_BUTTON_LEFT)
        {
            button = UIMouseButton::Left;
        }
        else if (mouse.GetMouseButton() == GLFW_MOUSE_BUTTON_RIGHT)
        {
            button = UIMouseButton::Right;
        }
        else if (mouse.GetMouseButton() == GLFW_MOUSE_BUTTON_MIDDLE)
        {
            button = UIMouseButton::Middle;
        }
        if (button != UIMouseButton::None)
        {
            const math::Vec2 position(mouse.GetX(), mouse.GetY());
            event.Handled = event.GetEventType() == EventType::MouseButtonPressed
                ? ui->RouteMouseDown(position, button)
                : ui->RouteMouseUp(position, button);
        }
    }

    const bool imeEditingBoundary =
        event.GetEventType() == EventType::MouseButtonPressed ||
        (event.GetEventType() == EventType::KeyPressed &&
            static_cast<KeyPressedEvent&>(event).GetKeyCode() == GLFW_KEY_TAB);
    const UIInputText* currentIMEOwner =
        dynamic_cast<UIInputText*>(ui->GetFocusedElement());
    if (imeWasActive == true && imeEditingBoundary == true &&
        (currentIMEOwner != imeOwner ||
            (currentIMEOwner != nullptr &&
                currentIMEOwner->GetIMEComposition().IsActive() == false)))
    {
        Window* window = m_WindowManager.GetWindow(id);
        if (window != nullptr)
        {
            window->CancelIMEComposition();
        }
    }
}

bool Application::RouteUIKeyEvent(UIContext& context, const UIKeyEvent& event,
    const std::vector<Scope<Layer>>& layers)
{
    UIKeyEvent input = event;
    input.Context = &context;
    if (context.RouteKeyEvent(input) == true)
    {
        return true;
    }
    for (auto it = layers.rbegin(); it != layers.rend(); ++it)
    {
        if (*it != nullptr && (*it)->OnUIKeyEvent(input) == true)
        {
            return true;
        }
    }
    return false;
}

void Application::OnEvent(Event& event)
{
    // 現段階ではEvent確認用ログを残しています。
    // Editor入力が増えてログ量が問題になった場合はDebug Logger側へ移行する想定です。
    std::cout << event.ToString() << std::endl;

    // UI側でFocus/編集位置が変わる前のIME所有者を記録します。
    // WindowからのCommit通知自体ではOSへ取消を返さず、Tab/Mouse Downだけを同期境界にします。
    UIInputText* imeOwner = m_RavenUIEnabled == true
        ? dynamic_cast<UIInputText*>(m_UIContext.GetFocusedElement()) : nullptr;
    const bool imeWasActive = imeOwner != nullptr &&
        imeOwner->GetIMEComposition().IsActive() == true;

    // WindowCloseはApplication自身が処理すべき最上位Eventです。
    // 処理済みにしてLayer側へ不要な伝播を行わないようにします。
    if (event.GetEventType() == EventType::WindowClose)
    {
        m_Running = false;
        event.Handled = true;
    }

    // WindowがFocusを失った場合、OS側でMouse Upが別Windowへ配送される可能性があります。
    // Capture所有WidgetへCancelを通知してからPressedも解除し、Slider/SplitterのDragging残留を防ぎます。
    // Focus Event自体はLayerも利用できるためHandledにはせず、後段へ通常通り伝播させます。
    if (m_RavenUIEnabled == true &&
        event.GetEventType() == EventType::WindowFocusLost)
    {
        m_UIContext.CancelMouseCapture();
        // OSのFocus喪失でも編集中の数値を確定し、再Focus時に途中入力を残しません。
        m_UIContext.ClearFocus();
    }

    // Fade / Scene交換待ち / FadeIn中は操作Eventをここで消費します。
    // Window lifecycle EventはResize・Close・Focus後処理に必要なためブロックしません。
    // Transition開始前から残っているCapture/Focusも解除し、Fade完了後にPressed状態等を持ち越しません。
    if (m_SceneTransitionController.BlocksInput() == true && event.Handled == false)
    {
        const EventType type = event.GetEventType();
        const bool inputEvent =
            type == EventType::KeyPressed ||
            type == EventType::KeyReleased ||
            type == EventType::CharacterTyped ||
            type == EventType::IMEComposition ||
            type == EventType::MouseMoved ||
            type == EventType::MouseButtonPressed ||
            type == EventType::MouseButtonReleased ||
            type == EventType::MouseScrolled;

        if (inputEvent == true)
        {
            if (m_RavenUIEnabled == true)
            {
                m_UIContext.CancelMouseCapture();
                m_UIContext.ClearFocus();
            }
            event.Handled = true;
            return;
        }
    }

    // ========================================================================
    // Raven UI Keyboard Event routing
    // ========================================================================
    // Platform Key CodeはApplication境界でSemantic UIKeyへ変換します。
    // ModifierもCore Eventが保持する入力時点のsnapshotを使い、後からInput pollingしません。
    if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::KeyPressed)
    {
        KeyPressedEvent& keyEvent = static_cast<KeyPressedEvent&>(event);
        UIKeyEvent uiEvent;
        uiEvent.Key = ToUIKey(keyEvent.GetKeyCode());
        uiEvent.Pressed = true;
        uiEvent.Repeat = keyEvent.IsRepeat();
        uiEvent.Shift = (keyEvent.GetModifiers() & GLFW_MOD_SHIFT) != 0;
        uiEvent.Control = (keyEvent.GetModifiers() & GLFW_MOD_CONTROL) != 0;
        uiEvent.Super = (keyEvent.GetModifiers() & GLFW_MOD_SUPER) != 0;
        uiEvent.Context = &m_UIContext;
        event.Handled = RouteUIKeyEvent(m_UIContext, uiEvent, m_Layers);
    }
    else if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::KeyReleased)
    {
        KeyReleasedEvent& keyEvent = static_cast<KeyReleasedEvent&>(event);
        UIKeyEvent uiEvent;
        uiEvent.Key = ToUIKey(keyEvent.GetKeyCode());
        uiEvent.Pressed = false;
        uiEvent.Shift = (keyEvent.GetModifiers() & GLFW_MOD_SHIFT) != 0;
        uiEvent.Context = &m_UIContext;
        event.Handled = RouteUIKeyEvent(m_UIContext, uiEvent, m_Layers);
    }

    if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::CharacterTyped)
    {
        CharacterTypedEvent& characterEvent = static_cast<CharacterTypedEvent&>(event);
        event.Handled = m_UIContext.RouteCharacterEvent(characterEvent.GetCodepoint());
    }

    // CoreのIME通知をFocus所有Widgetへ橋渡しします。
    // UI無効時や未処理の場合はLayerへ従来どおり伝播します。
    if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::IMEComposition)
    {
        IMECompositionEvent& imeEvent = static_cast<IMECompositionEvent&>(event);
        UIIMEEvent uiEvent;
        switch (imeEvent.GetCompositionType())
        {
        case IMECompositionEventType::Begin: uiEvent.Type = UIIMEEventType::Begin; break;
        case IMECompositionEventType::Update: uiEvent.Type = UIIMEEventType::Update; break;
        case IMECompositionEventType::Commit: uiEvent.Type = UIIMEEventType::Commit; break;
        case IMECompositionEventType::End: uiEvent.Type = UIIMEEventType::End; break;
        case IMECompositionEventType::Cancel: uiEvent.Type = UIIMEEventType::Cancel; break;
        default: break;
        }
        uiEvent.Text = imeEvent.GetText();
        uiEvent.Cursor = imeEvent.GetCursor();
        uiEvent.SelectionStart = imeEvent.GetSelectionStart();
        uiEvent.SelectionEnd = imeEvent.GetSelectionEnd();
        event.Handled = m_UIContext.RouteIMEEvent(uiEvent);
    }

    // ========================================================================
    // Raven UI Mouse Event routing
    // ========================================================================
    // Platform Mouse EventをUIContextのHit Test / Bubble Routingへ変換します。
    // Button / Scroll Eventも入力発生時の座標を自身に保持するため、ApplicationはInput pollingを行わず
    // Event snapshotだけからUI routingできます。これにより入力時刻と座標の対応を維持します。
    // UIEvent側でHandledになった場合だけCore EventもHandledとして、背後Layerへの入力漏れを防ぎます。
    if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::MouseMoved)
    {
        MouseMovedEvent& mouseEvent = static_cast<MouseMovedEvent&>(event);
        event.Handled = m_UIContext.RouteMouseMove(math::Vec2(mouseEvent.GetX(), mouseEvent.GetY()));
    }
    else if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::MouseScrolled)
    {
        MouseScrolledEvent& mouseEvent = static_cast<MouseScrolledEvent&>(event);
        event.Handled = m_UIContext.RouteMouseScroll(
            math::Vec2(mouseEvent.GetX(), mouseEvent.GetY()),
            math::Vec2(mouseEvent.GetOffsetX(), mouseEvent.GetOffsetY()));
    }
    else if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::MouseButtonPressed)
    {
        MouseButtonPressedEvent& mouseEvent = static_cast<MouseButtonPressedEvent&>(event);

        UIMouseButton uiButton = UIMouseButton::None;
        if (mouseEvent.GetMouseButton() == GLFW_MOUSE_BUTTON_LEFT)
        {
            uiButton = UIMouseButton::Left;
        }
        else if (mouseEvent.GetMouseButton() == GLFW_MOUSE_BUTTON_RIGHT)
        {
            uiButton = UIMouseButton::Right;
        }
        else if (mouseEvent.GetMouseButton() == GLFW_MOUSE_BUTTON_MIDDLE)
        {
            uiButton = UIMouseButton::Middle;
        }

        if (uiButton != UIMouseButton::None)
        {
            event.Handled = m_UIContext.RouteMouseDown(
                math::Vec2(mouseEvent.GetX(), mouseEvent.GetY()), uiButton);
        }
    }
    else if (m_RavenUIEnabled == true && event.Handled == false &&
        event.GetEventType() == EventType::MouseButtonReleased)
    {
        MouseButtonReleasedEvent& mouseEvent = static_cast<MouseButtonReleasedEvent&>(event);

        UIMouseButton uiButton = UIMouseButton::None;
        if (mouseEvent.GetMouseButton() == GLFW_MOUSE_BUTTON_LEFT)
        {
            uiButton = UIMouseButton::Left;
        }
        else if (mouseEvent.GetMouseButton() == GLFW_MOUSE_BUTTON_RIGHT)
        {
            uiButton = UIMouseButton::Right;
        }
        else if (mouseEvent.GetMouseButton() == GLFW_MOUSE_BUTTON_MIDDLE)
        {
            uiButton = UIMouseButton::Middle;
        }

        if (uiButton != UIMouseButton::None)
        {
            event.Handled = m_UIContext.RouteMouseUp(
                math::Vec2(mouseEvent.GetX(), mouseEvent.GetY()), uiButton);
        }
    }

    // Focus移動・同じ入力欄でのCaret再配置はUIInputTextの未確定表示を破棄します。
    // OS側のIMEにも取消を依頼し、古い置換範囲へ後から確定文字が届くのを防ぎます。
    const bool imeEditingBoundary =
        event.GetEventType() == EventType::MouseButtonPressed ||
        (event.GetEventType() == EventType::KeyPressed &&
            static_cast<KeyPressedEvent&>(event).GetKeyCode() == GLFW_KEY_TAB);
    const UIInputText* currentIMEOwner = m_RavenUIEnabled == true
        ? dynamic_cast<UIInputText*>(m_UIContext.GetFocusedElement()) : nullptr;
    if (imeWasActive == true && imeEditingBoundary == true &&
        (currentIMEOwner != imeOwner ||
            (currentIMEOwner != nullptr &&
                currentIMEOwner->GetIMEComposition().IsActive() == false)))
    {
        m_Window->CancelIMEComposition();
    }

    // ========================================================================
    // Layer Event propagation
    // ========================================================================
    // Eventがまだ処理されていない場合だけLayerへ逆順伝播します。
    // 後から積まれたLayerほど前面にあるものとして先に入力を受け取るため、
    // EditorLayer / Overlay / Gizmo等がRuntime Layerより先に入力を消費できます。
    //
    // いずれかのLayerがevent.Handled = trueにした時点で伝播を終了します。
    for (auto it = m_Layers.rbegin(); it != m_Layers.rend(); ++it)
    {
        if (event.Handled == true)
        {
            break;
        }

        if (*it != nullptr)
        {
            (*it)->OnEvent(event);
        }
    }

    // Scene内部LayerはAdditiveを前面として逆順に入力を受け取ります。
    // Event処理中のUnload/Scene交換は予約だけなので、この走査中にSceneは破棄されません。
    m_SceneManager.ForEachSceneReverse(
        [&event](const SceneInstanceView& instance)
        {
            if (event.Handled == false && instance.ScenePointer != nullptr)
            {
                instance.ScenePointer->OnEvent(event);
            }
        });
}

} // namespace Raven
