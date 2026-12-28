#pragma once
#include "Raven/Core/Jobs/JobSystem.h"
#include "Raven/Core/ApplicationState.h"
#include "Raven/Audio/AudioService.h"
#include "Raven/Assets/TextureAsset.h"
#include "Raven/Core/Window.h"
#include "Raven/Core/WindowManager.h"
#include "Raven/Core/Input.h"
#include "Raven/Core/KeyCodes.h"

#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneManager.h"
#include "Raven/Scene/SceneFactory.h"
#include "Raven/Scene/SceneTransitionController.h"
#include "Raven/Scene/SceneStreamingController.h"
#include "Raven/Renderer/RHI/ISceneRuntime.h"
#include "Raven/Renderer/RHI/RHIExplicitSceneSpecification.h"
#include "Raven/Renderer/Renderer.h"
#include "Raven/Renderer/Layer/Layer.h"
#include "Raven/Core/Event.h"
#include "Raven/UI/Core/UIContext.h"
#include "Raven/UI/Immediate/UIImmediateContext.h"
#include "Raven/UI/Navigation/UINavigationManager.h"

#if defined(_DEBUG)
#include "Raven/UI/Debug/UITreeMutationValidation.h"
#endif

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <unordered_map>
#include <iostream>

namespace Raven
{

class RHISceneFrameLifecycle;
class RHIComputeCommandEncoder;
enum class RHIFrameResult;
class UIDockSpace;
struct UIDockTabRestoreRecord;
class UIWindow;

struct ApplicationSpecification
{
    WindowProps WindowProperties{};
    bool EnableRavenUI = true;
    // DX12/Vulkan通常Applicationで使用するScene Pipeline/Shader設定です。
    // OpenGLはMaterialごとにPipelineを選ぶため参照しません。
    RHIExplicitSceneSpecification ExplicitScene{};
    // 既存Editor UIへ重ねるため、Physics Debug Panelは明示的に有効化します。
    bool EnablePhysicsDebugImmediatePanel = false;
    // 文字表示用Atlasは呼び出し側がGPU Context有効時に生成・共有します。
    Ref<UIFontAtlas> PhysicsDebugImmediateFont;
    // Runtime UI全体で共有するFont Atlasです。GPU Context有効後に生成したAtlasを注入します。
    Ref<UIFontAtlas> RuntimeUIFont;
    // Atlasを事前生成できない通常起動用。GPU初期化後にApplicationが生成します。
    // RuntimeUIFontが指定済みならそちらを優先し、OS固有のパス選択は起動側が担当します。
    std::string RuntimeUIFontPath;
    // 用途側で必要な文字だけを指定します。Coreは翻訳文やDictionaryを参照しません。
    std::vector<std::uint32_t> RuntimeUIFontAdditionalCodepoints;
};

class Application
{
public:
    Application();
    explicit Application(const ApplicationSpecification& specification);
    ~Application();

    void Run();

    // Explicit Sceneの準備→Acquire→描画をApplication側の共通Frame進行へ集約します。
    // Context/Runtimeは呼び出し元が所有し、ResizeRequiredは呼び出し元が処理します。
    static RHIFrameResult ExecuteExplicitSceneFrame(
        RHISceneFrameLifecycle& frame,
        const std::function<bool()>& prepare,
        const std::function<RHIFrameResult()>& drawPrepared);

    // 通常Applicationの1 Frameを、更新後のPrepareからPresentまで進めます。
    // 失敗時は準備済みSnapshotを破棄し、ResizeRequiredならRuntimeを再生成します。
    // 再生成できない場合はFatalErrorを返します。呼び出し側は重ねてEnd/Presentしません。
    static RHIFrameResult CompleteSceneFrame(ISceneRuntime& runtime, uint32_t width, uint32_t height);

    // Explicit Backendの独立Scene用Loopです。WindowとRuntimeは呼び出し元が所有します。
    // onSceneはRenderer Queueへ描画要求を積み、resizeはSwapChainとCameraを同期します。
    struct ExplicitSceneCallbacks
    {
        std::function<void()> OnScene;
        // Scene/Layer等のCPU更新。Renderer Queue構築前に呼び、dtは最大0.25秒に制限します。
        std::function<void(float)> OnUpdate;
        // Window EventをScene等へ渡します。WindowCloseの終了判定はGLFW側が担当します。
        std::function<void(Event&)> OnEvent;
        // Scene/Material/Meshの所有参照をDevice破棄前に解放します。
        std::function<void()> OnBeforeShutdown;
        std::function<bool(uint32_t, uint32_t, bool)> Resize;
        std::function<bool()> Prepare;
        std::function<RHIFrameResult()> DrawPrepared;
        // Acquire失敗時など、準備済みFrameの参照をResize/Shutdown前に解放します。
        std::function<void()> DiscardPrepared;
    };
    // Frame結果の後処理をWindow/GLFW Loopから分離します。
    // 戻り値は継続可能かどうか。ResizeRequiredでは必ず破棄→強制Resizeの順に実行します。
    // 単体テストではGPU Deviceを作らずCallbackの呼び出し順を検証できます。
    static bool HandleExplicitSceneFrameResult(RHIFrameResult result,
        uint32_t width, uint32_t height, const ExplicitSceneCallbacks& callbacks);

    // Window寸法変更時のResize失敗を共通Frame失敗と同じ後始末へ接続します。
    // 失敗したContextを再使用せず、呼び出し元の所有権境界でShutdownします。
    static bool HandleExplicitSceneResizeResult(bool resized,
        const ExplicitSceneCallbacks& callbacks);

    static int RunExplicitScene(Window& window, RHISceneFrameLifecycle& frame,
        const ExplicitSceneCallbacks& callbacks);

    // Explicit SceneのWindow/RuntimeをApplicationの実行境界へ移譲します。
    // Callbackは移譲後も有効なRuntime実体を参照する必要があります（Scope変数は参照しません）。
    // GPU ResourceをWindowより先に破棄し、終了順序をBackend間で統一します。
    static int RunOwnedExplicitScene(Scope<Window> window,
        Scope<ISceneRuntime> runtime, const ExplicitSceneCallbacks& callbacks)
    {
        if (window == nullptr || runtime == nullptr)
        {
            return 1;
        }
        RHISceneFrameLifecycle* frame = runtime->GetFrameLifecycle();
        if (frame == nullptr)
        {
            runtime->DiscardPreparedFrame();
            if (callbacks.OnBeforeShutdown != nullptr)
            {
                callbacks.OnBeforeShutdown();
            }
            Renderer::Shutdown();
            runtime->Shutdown();
            return 1;
        }
        const int exitCode = RunExplicitScene(*window, *frame, callbacks);
        // Frameの保持参照を最初に解放し、SceneとRendererのGPU Resourceを
        // RuntimeのDevice破棄前に解放します。
        if (callbacks.DiscardPrepared != nullptr)
        {
            callbacks.DiscardPrepared();
        }
        if (callbacks.OnBeforeShutdown != nullptr)
        {
            callbacks.OnBeforeShutdown();
        }
        Renderer::Shutdown();
        runtime->Shutdown();
        runtime.reset();
        window.reset();
        return exitCode;
    }

    // Scene固有の処理だけを呼び出し側から受け取り、Runtime操作のCallback配線を共通化します。
    // Hookはこの呼び出しが返るまで有効である必要があります。
    struct ExplicitSceneHooks
    {
        std::function<void()> OnScene;
        std::function<void(float)> OnUpdate;
        std::function<void(Event&)> OnEvent;
        std::function<void()> OnBeforeShutdown;
        std::function<void(uint32_t, uint32_t)> OnResizeCamera;
    };

    static int RunOwnedExplicitScene(Scope<Window> window,
        Scope<ISceneRuntime> runtime, const ExplicitSceneHooks& hooks)
    {
        if (window == nullptr || runtime == nullptr)
        {
            return 1;
        }
        if (runtime->IsInitialized() == false || hooks.OnScene == nullptr)
        {
            // 所有権を受け取った後の検証失敗でもSceneとGPU Resourceを残しません。
            runtime->DiscardPreparedFrame();
            if (hooks.OnBeforeShutdown != nullptr)
            {
                hooks.OnBeforeShutdown();
            }
            Renderer::Shutdown();
            runtime->Shutdown();
            return 1;
        }

        ISceneRuntime* runtimeHandle = runtime.get();
        uint32_t resizedWidth = runtimeHandle->GetWidth();
        uint32_t resizedHeight = runtimeHandle->GetHeight();
        ExplicitSceneCallbacks callbacks;
        callbacks.OnScene = hooks.OnScene;
        callbacks.OnUpdate = hooks.OnUpdate;
        callbacks.OnEvent = hooks.OnEvent;
        callbacks.OnBeforeShutdown = hooks.OnBeforeShutdown;
        callbacks.Prepare = [runtimeHandle]() { return runtimeHandle->PrepareFrame(); };
        callbacks.DrawPrepared = [runtimeHandle]() { return runtimeHandle->DrawPreparedFrame(); };
        callbacks.DiscardPrepared = [runtimeHandle]() { runtimeHandle->DiscardPreparedFrame(); };
        callbacks.Resize = [runtimeHandle, resizedWidth, resizedHeight,
            onResizeCamera = hooks.OnResizeCamera](uint32_t width, uint32_t height, bool force) mutable
        {
            // DX12のGetWidth/GetHeightはWindowの現在値を返すため、最後に成功した
            // SwapChainサイズを別途保持し、Window通知による先行更新を見逃しません。
            if (force == false && resizedWidth == width && resizedHeight == height)
            {
                return true;
            }
            if (runtimeHandle->Resize(width, height) == false)
            {
                return false;
            }
            resizedWidth = width;
            resizedHeight = height;
            if (onResizeCamera != nullptr)
            {
                onResizeCamera(width, height);
            }
            return true;
        };
        return RunOwnedExplicitScene(std::move(window), std::move(runtime), callbacks);
    }

    // Window/Runtime生成後の初期化とScene GPU準備も共通入口で実行します。
    // onInitializeSceneはScene構築とPrepareSceneを担当し、成功・失敗を問わず
    // Scene参照はRuntimeのDevice破棄より前にOnBeforeShutdownで解放します。
    static int RunInitializedExplicitScene(Scope<Window> window,
        Scope<ISceneRuntime> runtime,
        const RHIExplicitSceneSpecification& sceneSpecification,
        const ExplicitSceneHooks& hooks,
        const std::function<bool(ISceneRuntime&)>& onInitializeScene)
    {
        if (window == nullptr || runtime == nullptr)
        {
            return 1;
        }

        const auto shutdown = [&]()
        {
            runtime->DiscardPreparedFrame();
            if (hooks.OnBeforeShutdown != nullptr)
            {
                hooks.OnBeforeShutdown();
            }
            Renderer::Shutdown();
            runtime->Shutdown();
        };

        if (window->GetNativeWindow() == nullptr ||
            hooks.OnScene == nullptr || onInitializeScene == nullptr)
        {
            shutdown();
            return 1;
        }
        if (runtime->Init(*window, sceneSpecification.Pipeline, sceneSpecification.VertexShader,
            sceneSpecification.FragmentShader) == false)
        {
            shutdown();
            return 1;
        }
        if (onInitializeScene(*runtime) == false)
        {
            shutdown();
            return 1;
        }
        // 成功時の終了処理は既存Runnerに移譲し、二重Shutdownを避けます。
        return RunOwnedExplicitScene(std::move(window), std::move(runtime), hooks);
    }

    void OnEvent(Event& event);
    // UI Focus所有者を先に処理し、未処理キーだけを前面Layerから逆順に配送します。
    // Window/GPUを生成せず、Main/補助Windowで同じ配送契約を利用できます。
    static bool RouteUIKeyEvent(UIContext& context, const UIKeyEvent& event,
        const std::vector<Scope<Layer>>& layers);
    void UpdateLoadingScreen();

    // UI Action等から通常のWindow Closeと同じRun Loop終了を要求します。
    void RequestExit() { m_Running = false; }

    void PushLayer(Layer* layer);
    void PushLayer(Scope<Layer> layer);

    // 起動時など安全な境界で即時にSceneを差し替える互換APIです。
    void SetScene(Scope<Scene> scene);

    // Update / Event / UI callback中からScene切り替えを予約します。
    // 実際の破棄・OnCreateはPresent完了後のFrame境界で行います。
    void RequestSceneChange(Scope<Scene> scene);

    // Primary交換の影響を受けないApplication Lifetime Sceneです。
    // 起動時の即時設定と、Frame callback用の遅延設定を分けます。
    void SetPersistentScene(Scope<Scene> scene);
    void RequestPersistentSceneChange(Scope<Scene> scene);

    // Primaryへ重ねるSceneを安全なFrame境界でLoad/Unloadします。
    // Load時に返すIDは予約直後からUnload要求へ利用できます。
    SceneInstanceID LoadSceneAdditive(Scope<Scene> scene);
    SceneInstanceID LoadSceneAdditive(const std::string& sceneID);
    bool UnloadScene(SceneInstanceID sceneID);

    // Fade等の演出を伴うScene切り替え入口です。
    bool RequestSceneTransition(Scope<Scene> scene,
        const SceneTransitionSpecification& specification = {});

    // Scene IDを登録し、呼び出し側が具体Scene型を知らずに遷移できるようにします。
    bool RegisterScene(const std::string& sceneID, SceneFactoryFunction factory);
    bool RequestSceneChange(const std::string& sceneID);
    bool RequestSceneTransition(const std::string& sceneID,
        const SceneTransitionSpecification& specification = {});

    // Worker ThreadではCPU側Preparationのみを行い、Scene生成はMain Threadへ戻して実行します。
    bool RequestAsyncSceneTransition(const std::string& sceneID,
        SceneAsyncPreparation preparation,
        const SceneTransitionSpecification& specification = {});

    // Worker Preparation後にMain Thread専用Asset finalizeを挟むAsync遷移入口です。
    bool RequestAsyncSceneTransition(const std::string& sceneID,
        SceneAsyncPreparation preparation,
        SceneMainThreadFinalize finalize,
        const SceneTransitionSpecification& specification = {});

    // Scene ID Registryを介さず、Preparation結果をcaptureしたScene生成関数を利用する入口です。
    bool RequestAsyncSceneTransition(SceneAsyncPreparation preparation,
        SceneMainThreadFinalize finalize,
        SceneCreationFunction sceneCreation,
        const SceneTransitionSpecification& specification = {});
    bool CancelAsyncSceneTransition()
    {
        return m_SceneTransitionController.CancelAsyncTransition();
    }

    // EditorはApplicationの所有物を借用して表示・操作します。
    // 所有権を渡さず参照だけ公開することで、Scene/Windowの寿命管理は引き続きApplicationへ集約します。
    Scene* GetScene() { return m_SceneManager.GetActiveScene(); }
    const Scene* GetScene() const { return m_SceneManager.GetActiveScene(); }
    SceneFactory& GetSceneFactory() { return m_SceneFactory; }
    const SceneFactory& GetSceneFactory() const { return m_SceneFactory; }
    SceneManager& GetSceneManager() { return m_SceneManager; }
    const SceneManager& GetSceneManager() const { return m_SceneManager; }
    JobSystem& GetJobSystem() { return m_JobSystem; }
    SceneTransitionController& GetSceneTransitionController() { return m_SceneTransitionController; }
    const SceneTransitionController& GetSceneTransitionController() const { return m_SceneTransitionController; }
    SceneStreamingController& GetSceneStreamingController() { return m_SceneStreamingController; }
    const SceneStreamingController& GetSceneStreamingController() const { return m_SceneStreamingController; }
    ApplicationState& GetApplicationState() { return m_ApplicationState; }
    const ApplicationState& GetApplicationState() const { return m_ApplicationState; }
    AudioService& GetAudioService() { return m_AudioService; }
    const AudioService& GetAudioService() const { return m_AudioService; }
    TextureAssetManager& GetTextureAssetManager() { return m_TextureAssetManager; }
    const TextureAssetManager& GetTextureAssetManager() const { return m_TextureAssetManager; }
    Window& GetWindow() { return *m_Window; }
    const Window& GetWindow() const { return *m_Window; }
    Ref<RHIComputeCommandEncoder> CreateSceneComputeEncoder();

    // EditorLayerはRuntime本体を借用せず、Backend非依存のViewport操作だけをApplicationへ依頼します。
    // Main SceneをCaptureした後、ViewごとにBegin、Sceneの描画、Captureの順で呼びます。
    // 途中で中断したViewはDiscardします。初期化前のRuntimeではfalse/nullptrを返します。
    bool SupportsEditorViewportRendering() const;
    Ref<RHIOffscreenRenderTarget> CreateEditorViewportRenderTarget(
        const RHIOffscreenRenderTargetSpecification& specification);
    bool CaptureMainSceneFrame();
    bool BeginEditorViewportFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    void DiscardEditorViewportFrame(const Ref<RHIOffscreenRenderTarget>& renderTarget);
    bool CaptureEditorViewportFrame(
        const Ref<RHIOffscreenRenderTarget>& renderTarget, uint32_t selectedEntityID = 0u);

    WindowManager& GetWindowManager() { return m_WindowManager; }
    const WindowManager& GetWindowManager() const { return m_WindowManager; }
    WindowID GetMainWindowID() const { return m_MainWindowID; }

    // ========================================================================
    // Raven UI Context
    // ========================================================================
    // ApplicationはMainと補助Window用UIContextのLifetimeを所有します。
    // Editor固有WidgetをApplicationへ持ち込まず、EditorLayer / Runtime Layerが必要な時だけ
    // Contextを借用してDrawListへ描画要求を積める境界にしています。
    UIContext& GetUIContext() { return m_UIContext; }
    const UIContext& GetUIContext() const { return m_UIContext; }
    const UICompletedFrameMetrics& GetCompletedUIFrameMetrics() const { return m_CompletedUIFrameMetrics; }
    const Ref<UIFontAtlas>& GetRuntimeUIFont() const { return m_RuntimeUIFont; }
    UINavigationManager& GetUINavigationManager() { return m_UINavigationManager; }
    const UINavigationManager& GetUINavigationManager() const { return m_UINavigationManager; }
    // Scene固有Stackから独立し、Scene::OnDestroy()のClear対象にならないGlobal UI Stackです。
    UINavigationManager& GetGlobalUINavigationManager() { return m_GlobalUINavigationManager; }
    const UINavigationManager& GetGlobalUINavigationManager() const { return m_GlobalUINavigationManager; }

    // OS補助Window別のUIContext。Main Windowは従来のGetUIContext()を使用します。
    // OpenGLは共有Context、DX12/Vulkanは共有Device/QueueとWindow別SwapChainを使用します。
    WindowID CreateUIWindow(const WindowSpecification& specification);
    // Root直下Widgetを新しいOS補助Windowへ移す一括入口。
    // Window生成または移譲に失敗した場合、Widgetの元の所有権を維持します。
    WindowID DetachUIRootChildToNewWindow(WindowID sourceID, UIElement* child,
        const WindowSpecification& specification);
    // Dock TabのContentを新しいOS WindowのRootへ移譲します。
    // Window生成が失敗した場合はDockのTab/Contentを変更しません。
    // Close時は元Dock Paneへの復帰を試み、元Paneが無効ならMain Rootへ戻します。
    WindowID DetachDockTabToNewWindow(WindowID sourceID, UIDockSpace& dock,
        std::uint64_t leafId, std::uint64_t tabId,
        const WindowSpecification& specification);
    // 生存中の同じSource/Dockに属する切り離しTabを値で返します。
    // Close後のFrame境界復帰待ちも含め、保存のためにWidget Treeを変更しません。
    std::vector<UIDockTabRestoreRecord> GetDetachedDockTabs(
        WindowID sourceID, const UIDockSpace& dock) const;
    // Layer更新や入力Callbackなど、Main UI Frame中から安全に切り離しを予約します。
    // 実際のWindow生成とTree移譲はMain EndFrame後に実行し、成功時にCallbackへIDを返します。
    using UIDetachCompleted = std::function<void(WindowID)>;
    // Layer更新中などのFrame内からDock Tabの切り離しを予約します。
    // 完了Callbackには新Window ID、失敗時には0を渡します。
    bool RequestDetachDockTabToNewWindow(WindowID sourceID, UIDockSpace& dock,
        std::uint64_t leafId, std::uint64_t tabId,
        const WindowSpecification& specification, UIDetachCompleted onCompleted = {});
    bool RequestDetachUIRootChildToNewWindow(WindowID sourceID, UIElement* child,
        const WindowSpecification& specification, UIDetachCompleted onCompleted = {});
    // 論理Windowの外側ドラッグを既存のFrame境界移譲Queueへ接続します。
    // UIWindowはRoot直下に配置してください。OS Windowの生成・所有はWindowManagerへ委譲します。
    bool BindUIWindowViewportTransfer(WindowID sourceID, UIWindow& window);
    // 補助WindowからMain Rootへの復帰をFrame境界で予約します。
    bool RequestAttachUIWindowToMain(WindowID sourceID, UIWindow* window,
        const math::Vec2& mainLocalDropPosition);
    UIContext* GetWindowUIContext(WindowID id);
    // Main/補助WindowのRoot直下Widgetを同じObjectのまま移譲します。
    // 補助WindowのClose時はRoot直下の通常WidgetをMainへ自動復帰させます。
    bool TransferUIRootChild(WindowID sourceID, WindowID destinationID, UIElement* child);

private:
    void ConfigureUIClipboard(UIContext& context, WindowID windowID);
    bool PrepareAllScenesForRuntime();
    void ShutdownSceneRuntime();
    bool m_Running = true;
    std::unique_ptr<Window> m_Window;
    // Device・Frame境界・補助Windowの描画Resourceは、全BackendでRuntimeが所有します。
    // Main Windowより先に破棄します。
    Scope<ISceneRuntime> m_SceneRuntime;
    // ManagerはMain Windowを借用登録します。宣言順によりManagerが先に破棄されます。
    WindowManager m_WindowManager;
    WindowID m_MainWindowID = 0;
    std::vector<Scope<Layer>> m_Layers;
    // Sceneの所有権とDeferred切り替えはSceneManagerへ集約します。
    SceneFactory m_SceneFactory;
    SceneManager m_SceneManager;
    // Factory/Managerを借用し、World側が求めるStage集合をAdditive Scene差分へ変換します。
    SceneStreamingController m_SceneStreamingController{ m_SceneManager, m_SceneFactory };
    // JobSystemはControllerより後に破棄される宣言順とし、Controller Destructorが
    // Preparation完了を待つ間もWorker Poolの寿命を保証します。
    JobSystem m_JobSystem;
    // SceneManager / JobSystemより先に破棄される宣言順とし、借用参照寿命を保証します。
    SceneTransitionController m_SceneTransitionController{ m_SceneManager, m_JobSystem };
    // Main ThreadでfinalizeされたRuntime Texture AssetをApplication Lifetimeで共有します。
    TextureAssetManager m_TextureAssetManager;
    // Scene交換に依存しないGame/Application状態とAudio backendをApplicationが所有します。
    ApplicationState m_ApplicationState;
    AudioService m_AudioService;

    // Main Window用のRaven UI frame状態です。
    // Renderer backendは次段階でOpenGLUIRendererを実装した後、UIContext::SetRenderer()から
    // 注入します。それまではCPU側DrawList構築だけを安全に先行できます。
    UIContext m_UIContext;
    UICompletedFrameMetrics m_CompletedUIFrameMetrics;
    // Scene上のScreen StackはMain UIContextのRootへ接続し、SceneManagerとは独立して管理します。
    // 宣言順によりNavigationManagerがUIContextより先に破棄され、Screenを安全にTreeから外します。
    UINavigationManager m_UINavigationManager{ m_UIContext };
    // Global StackはScene固有Stackと別所有にし、Title/GameのClearで破棄されません。
    UINavigationManager m_GlobalUINavigationManager{ m_UIContext };
    // UIContextより先に破棄し、Immediate Widgetの参照寿命を保ちます。
    UIImmediateContext m_ImmediateUI{ m_UIContext };
    bool m_PhysicsDebugImmediatePanelEnabled = false;
    Ref<UIFontAtlas> m_PhysicsDebugImmediateFont;
    Ref<UIFontAtlas> m_RuntimeUIFont;
    std::unordered_map<WindowID, Scope<UIContext>> m_AuxiliaryUIContexts;
    struct DetachedDockTab
    {
        WindowID SourceID = 0;
        UIDockSpace* Dock = nullptr; // 復帰時は生存Treeと照合するまで参照しません。
        UIElement* Content = nullptr;
        std::uint64_t LeafID = 0u;
        std::uint64_t TabID = 0u;
        std::string Title;
        bool Closable = true;
        std::size_t TabIndex = 0u;
        std::uint64_t SelectedTabId = 0u;
        std::uint64_t DetachOrder = 0u;
    };
    std::unordered_map<WindowID, DetachedDockTab> m_DetachedDockTabs;
    struct PendingClosedUIChild
    {
        Scope<UIElement> Content;
        DetachedDockTab DockTab;
        bool HasDockTab = false;
    };
    // Main Frame中にWindowが閉じてもWidgetの所有権を失わず、EndFrame後に復帰します。
    std::vector<PendingClosedUIChild> m_PendingClosedUIChildren;
    void FlushPendingClosedUIChildren();
    struct PendingUIDetach
    {
        WindowID SourceID = 0;
        UIElement* Child = nullptr; // 実行前にRootの生存Child一覧と照合し、直接参照しません。
        WindowSpecification Specification;
        UIDetachCompleted OnCompleted;
    };
    std::vector<PendingUIDetach> m_PendingUIDetaches;
    struct PendingDockTabDetach
    {
        WindowID SourceID = 0;
        UIDockSpace* Dock = nullptr; // Flush時にRootから辿れる生存Elementと照合します。
        std::uint64_t LeafID = 0u;
        std::uint64_t TabID = 0u;
        WindowSpecification Specification;
        UIDetachCompleted OnCompleted;
    };
    std::vector<PendingDockTabDetach> m_PendingDockTabDetaches;
    struct PendingUIAttach
    {
        WindowID SourceID = 0;
        UIWindow* Child = nullptr; // Flush時にRootの生存Childと照合します。
        math::Vec2 MainLocalDropPosition{};
    };
    std::vector<PendingUIAttach> m_PendingUIAttaches;
    void FlushPendingUIDetaches();
    void CompleteReleasedUIWindowDrags();
    void OnAuxiliaryUIEvent(WindowID id, Event& event);
    bool m_RavenUIEnabled = true;

#if defined(_DEBUG)
    // Tree Mutation検証はCapture / Hover / PressedのContext状態も自己判定するため、
    // 構築時にMain Window用UIContextを借用します。Rootが検証TreeのLifetimeを所有します。
    bool m_UITreeMutationValidationAttached = false;
#endif

};

} // namespace Raven
