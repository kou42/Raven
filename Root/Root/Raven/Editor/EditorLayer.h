#pragma once

#include "Raven/Editor/EditorCamera.h"
#include "Raven/Editor/EditorDockLayout.h"
#include "Raven/Editor/EditorGizmo.h"
#include "Raven/Editor/Panels/AnimationDebugRavenPanel.h"
#include "Raven/Editor/Panels/EditorViewportRavenPanel.h"
#include "Raven/Editor/Panels/InspectorRavenPanel.h"
#include "Raven/Editor/Panels/InspectorController.h"
#include "Raven/Editor/Panels/SceneHierarchyRavenPanel.h"
#include "Raven/Editor/Panels/StatisticsRavenPanel.h"
#include "Raven/Editor/Panels/DiagnosticsRavenPanel.h"
#include "Raven/Renderer/Layer/Layer.h"
#include "Raven/Scene/Entity.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace Raven
{
namespace tests
{
void RunEditorSceneLifetimeSelfTests();
}
class Application;
class Material;
class RHIOffscreenRenderTarget;
class UIElement;
class UIDockSpace;
class UIMenuBar;

// ============================================================================
// EditorLayer
// ============================================================================
// Raven Editor全体の入口となるLayerです。
//
// ApplicationはWindow / Scene / Layer更新 / Raven UIのフレーム境界といった
// 「アプリケーションを動かすための基盤処理」だけを担当し、Editor固有のUIや操作は
// このLayer以下へ分離します。
//
// EditorLayer自身へ全UI処理を詰め込むのではなく、
// StatisticsPanel / AnimationDebugPanel / SceneHierarchyPanel / InspectorPanel等を
// 個別クラスとして追加し、EditorLayerはそれらを束ねる役割に留めます。
//
// 今後の責務イメージ:
//   EditorLayer
//     - Editor全体の更新・入力の入口
//     - Active SceneなどRuntime状態と各Panelの橋渡し
//     - DockSpace / MenuBarなどEditor全体UIの管理
//     - Entity選択状態の共有
//     - Scene View / Game Viewのoff-screen描画管理
//     - Editor Camera / Gizmo等のEditor専用機能の統括
//     - 各Panelの表示とSnapshot更新契機の管理
//
// 一方、FPS表示やHierarchy描画など個々のUI詳細はPanel側へ置きます。
// 描画先の具体的なGraphics API処理もPlatform側へ置き、EditorLayerは
// 共通のRHIOffscreenRenderTargetだけを利用します。
// この境界を維持することで、Editor機能追加のたびにApplicationやEditorLayerが
// 巨大化したり、Editor層へ特定Graphics API依存が漏れることを避けます。
class EditorLayer : public Layer
{
public:
    // Applicationそのものを所有するのではなく参照だけ受け取ります。
    // EditorはApplicationが管理するWindow / Active Scene等を参照する必要がありますが、
    // それらのLifetime管理は引き続きApplication側の責務です。
    explicit EditorLayer(Application& application);
    ~EditorLayer() override = default;

    // Editor専用リソースやPanelの初期化入口です。
    // Scene View / Game View用のRHI off-screen Targetを、全Backend共通の契約で生成します。
    // 未対応Explicit BackendではBackend非依存状態だけを初期化し、GPU Resourceは生成しません。
    void OnAttach() override;

    // Editor専用リソースやPanelの終了処理入口です。
    // Applicationの破棄順序により、この時点ではGraphics Contextがまだ有効なので、
    // Framebuffer等のGPU Resourceもここで安全に解放します。
    void OnDetach() override;

    // 旧Sceneの破棄前にFrame間の非所有参照と編集Sessionを解除します。
    void OnActiveSceneChanging(Scene* scene) override;

    // Editor Cameraや将来のGizmo状態など、Runtime Sceneとは独立した更新を行います。
    // 現在はScene Viewがhoverされている間だけEditorCameraへ入力を渡します。
    void OnUpdate(float dt) override;

    // Editorが必要とする3D描画の入口です。
    // 現在はScene/Game View用Framebufferへのoff-screen描画を担当し、将来的には
    // Scene View専用のGrid / Selection Outline / Gizmo等もこの描画経路へ追加します。
    void OnRender() override;

    void OnRavenUIRender(float dt) override;

    // Editor Camera / Gizmo / Shortcut等の入力処理入口です。
    // EditorがEventを消費した場合はevent.Handledを設定し、Runtime側への伝播を止めます。
    // Scene Viewのhover/focus状態と組み合わせた入力ルーティングを今後ここへ追加します。
    void OnEvent(Event& event) override;
    bool OnUIKeyEvent(const UIKeyEvent& event) override;

private:
    friend void tests::RunEditorSceneLifetimeSelfTests();
    // GPU/UIをAttachしないCPU回帰でも、同じ解除処理を検証できるようにします。
    EditorLayer();
    void ValidateSelectedEntity(Scene* activeScene);

    // Raven UI Editor shellはEditorLayerだけが所有し、Applicationには具体的なPanelを知らせません。
    // Panel WidgetはDock TabのContentへ移しますが、Panel classのRuntime Snapshot/編集中状態は
    // EditorLayer所有のまま維持し、Tabの表示切替やLayout再構築で破棄しません。
    bool AttachRavenEditorShell();
    void SaveRavenEditorDockLayout();
    void DetachRavenEditorShell();
    void UpdateRavenEditorShellGeometry();
    void SetRavenDockPanelVisible(EditorDockTabId tabId, bool visible);
    void ToggleRavenDockPanel(EditorDockTabId tabId);
    bool IsRavenDockPanelVisible(EditorDockTabId tabId) const;
    UIElement* GetRavenPanelRoot(EditorDockTabId tabId) const;

    // 選択Entityが現在のActive Sceneに属し、かつGenerationまで含めて生存しているかを検証します。
    // Runtime側でDestroyされた場合やApplication::SetScene()でSceneが差し替わった場合に、
    // Inspector/Gizmoが古いEntityを参照し続けないためのEditor共通ガードです。
    void ValidateSelectedEntity();
    void SetSelectedEntity(Entity entity);

    // ========================================================================
    // Editor Viewports
    // ========================================================================
    // Scene View / Game ViewはMain framebufferを直接透過表示するのではなく、
    // それぞれ専用FramebufferのColor Attachment TextureをRaven UI Panel内へ表示します。
    //
    // WindowのContentRegionサイズを保存し、次のOnRender()で同じ大きさのTargetへ
    // 交換することでDock/Window Resizeへ追従します。
    // 寸法と用途が一致する間は再生成しません。生成に失敗した場合は旧Targetを保持し、
    // falseを返してそのFrameの描画だけを省略します。
    bool EnsureViewportRenderTarget(Ref<RHIOffscreenRenderTarget>& target,
        float width, float height, bool enableEntityPicking, const char* debugName);

    // Scene ViewをTargetへ描画し、選択Outlineと要求済みのEntity Pickingまでを処理します。
    // Backendによる違いは、描画命令をその場で発行するか(Legacy Queue)、
    // Snapshotとして取得しFrame終了時に描画するか(Explicit Runtime)だけです。
    bool RenderSceneView(Scene& scene);
    // Game ViewはRuntime Cameraを使用し、OutlineとPickingを持ちません。
    bool RenderGameView(Scene& scene);

    // 指定Cameraを利用してActive Sceneの描画命令を積みます。
    // Scene ViewではEditorCameraをCamera基底参照としてそのまま渡し、Runtime Cameraとは
    // 独立した視点で描画します。View/Projectionを個別引数として渡さないことで、
    // EditorLayer側も具体的なCamera内部表現へ依存しない構造にします。
    // SceneがSceneViewportRendererを実装していない場合は通常OnRender()へfallbackします。
    void DrawSceneWithCamera(Scene& scene, const Camera& camera);

    // Scene View専用のEntity Picking Passです。
    // 通常Scene描画後のDepth Bufferを再利用し、Color Attachment 1(R32I)だけへEntityIndexを書き込みます。
    // 既存Material/ShaderへPicking出力を追加しないため、ゲーム描画ShaderとEditor機能を分離できます。
    // 未処理の要求があるFrameだけ描画します。Legacy Queueを使うOpenGLだけが呼び出します。
    void RenderEntityPickingPass(
        const Ref<RHIOffscreenRenderTarget>& renderTarget,
        const Camera& camera);
    void DrawPickableEntities(Scene& scene, const Camera& camera);

    // UI側で実表示矩形から変換済みの、左上原点のPixelを受け取りPickingを要求します。
    // 結果は後続のOnUpdate()で受け取り、描画時のGenerationと組み合わせて選択へ反映します。
    void PickSceneEntityAt(std::uint32_t pixelX, std::uint32_t pixelY);
    void ConsumePickingResult();
    void ApplyPickedEntityID(std::int32_t entityID, Scene* activeScene);
    // 整数AttachmentにはEntityIndexしか書けないため、描画したFrameのGenerationを記録します。
    // 結果が届くまでにIndexが再利用されても、別のEntityを選択しません。
    void CapturePickingGenerations(Scene& scene);
    void ResetPicking();

    // Scene View専用のSelection Outline Passです。
    // 選択EntityのMeshを少し拡大した「Inverted Hull」として再描画し、Front FaceをCullすることで
    // 元Geometryの外側へはみ出したBack Faceだけを単色表示します。
    // Stencilを使わないためPipeline State追加を最小限にしつつ、通常ゲーム描画とは完全に分離します。
    void RenderSelectionOutlinePass(const Camera& camera);

private:
    // ========================================================================
    // Application reference
    // ========================================================================
    // ApplicationはEditorLayerより長生きするため非所有ポインタとして保持します。
    // Scene切り替え後もApplication::GetScene()を毎frame参照することで、古いSceneポインタを
    // Panel側へ保持し続けることを避けます。
    //
    // EditorLayer側でApplicationを所有しないことが重要です。
    // 所有関係は Application -> EditorLayer の一方向に保ち、循環所有を作りません。
    Application* m_Application = nullptr;

    // ========================================================================
    // Editor Selection
    // ========================================================================
    // Hierarchy / Inspector / Scene View / Gizmoが共有する「現在選択中のEntity」です。
    // EntityはIndex + Generation + Sceneを持つため、単なるEntityIndexだけを保存するよりも
    // Index再利用やScene切替に対して安全に選択状態を検証できます。
    //
    // 選択状態をSceneHierarchyPanel内部へ閉じ込めないことが重要です。
    // Inspectorはこの同じEntityを受け取り、さらにScene ViewのSelection表示やGizmoも
    // 同じ選択Entityを利用することでEditor全体の選択状態を一元化できます。
    Entity m_SelectedEntity{};

    // ========================================================================
    // Editor Panels
    // ========================================================================
    // PanelはEditorLayerが所有しますが、Active Scene等のRuntimeオブジェクトは所有しません。
    // 必要なRuntime参照は各UI Render HookでSnapshot化し、Scene差し替えにも追従します。
    DiagnosticsRavenPanel m_DiagnosticsRavenPanel;
    StatisticsRavenPanel m_StatisticsRavenPanel;
    AnimationDebugRavenPanel m_AnimationDebugRavenPanel;
    SceneHierarchyRavenPanel m_SceneHierarchyRavenPanel;
    // 逆順破棄でViewを先に破棄します。ViewのCallbackがControllerより長生きしない宣言順です。
    InspectorController m_InspectorController;
    InspectorRavenPanel m_InspectorRavenPanel;
    EditorViewportRavenPanel m_SceneViewportRavenPanel;
    EditorViewportRavenPanel m_GameViewportRavenPanel;

    // ========================================================================
    // Editor Camera
    // ========================================================================
    // Scene View専用Cameraです。Runtime SceneのCamera状態とは分離しているため、Editorで視点を
    // 移動・回転してもGame Viewやゲームロジック側のCameraには影響しません。
    // Scene描画時にはCamera基底参照としてSceneViewportRendererへ渡します。
    EditorCamera m_EditorCamera;
    EditorTransformGizmoController m_RavenViewportGizmo;

    // Scene Viewを所有するUI Backendから得たhover/focus状態です。
    // 保持中のHit Test状態と現在Pointer位置を使います。
    // 両方が成立した場合だけEditor CameraのInput pollingを許可します。
    bool m_SceneViewportHovered = false;
    bool m_SceneViewportFocused = false;

    // ========================================================================
    // Editor Viewport resources
    // ========================================================================
    // Scene ViewとGame Viewを最初から別Targetにします。
    // Scene ViewはEditor Camera、Game ViewはRuntime Cameraで描画し、さらに今後Scene Viewだけに
    // Grid / Selection Outline / Gizmo等を追加できる構造にしています。
    //
    // 生成はApplicationへ委譲し、同じTargetを描画とRaven UIで共有します。
    // Targetは寸法不変とし、Resize時はRef全体を交換して旧ResourceのFence Lifetimeを保ちます。
    Ref<RHIOffscreenRenderTarget> m_SceneRHIRenderTarget;
    Ref<RHIOffscreenRenderTarget> m_GameRHIRenderTarget;

    // DX12/VulkanのReadbackは数Frame遅延できます。要求時のSceneとSequenceを保持し、
    // Scene交換後または新しいClickより古い結果を現在の選択へ適用しません。
    Scene* m_PickingScene = nullptr;
    std::uint64_t m_PickingSequence = 0u;
    std::unordered_map<EntityIndex, EntityGeneration> m_PickingGenerations;

    // Picking Pass専用Materialです。
    // ゲーム内Materialを変更せず、EditorだけがR32I AttachmentへEntityIndexを書き込むために使用します。
    Ref<Material> m_EntityPickingMaterial;

    // Selection Outline専用Materialです。
    // 選択Entityを通常Materialとは別Pipelineで拡大描画し、ゲーム用Material/Shaderの状態を変更しません。
    Ref<Material> m_SelectionOutlineMaterial;

    // 各Viewport Panelから取得した次Frame用RenderTarget Pixel数です。
    // Viewport Panelの論理DIPへ
    // Window framebuffer倍率を適用した実Pixel数を保存します。
    // UI構築後に更新し次のOnRender()でResizeするため、1Frame遅延を前提にします。
    float m_SceneViewportWidth = 1280.0f;
    float m_SceneViewportHeight = 720.0f;
    float m_GameViewportWidth = 1280.0f;
    float m_GameViewportHeight = 720.0f;

    // ========================================================================
    // Editor Window visibility
    // ========================================================================
    // Editor Windowの表示状態はEditorLayerが一元管理します。
    // Panel内部にEditor全体のWindow管理状態を持たせないことで、MenuBarや将来の
    // Workspace保存機能から一元的に表示状態を制御できるようにします。
    bool m_ShowStatisticsPanel = true;
    bool m_ShowDiagnosticsPanel = true;
    bool m_ShowAnimationDebugPanel = true;
    bool m_ShowSceneHierarchyPanel = true;
    bool m_ShowInspectorPanel = true;
    bool m_ShowSceneView = true;
    bool m_ShowGameView = true;

    // Raven UI版Editor shellのRoot/Menu/Dockです。Root以下の所有権はUIContextが持ち、
    // EditorLayerはFrame更新と安全なDetachのための非所有参照だけを保持します。
    UIElement* m_RavenEditorRoot = nullptr;
    UIMenuBar* m_RavenEditorMenuBar = nullptr;
    UIDockSpace* m_RavenEditorDockSpace = nullptr;
    UIElement* m_RavenHiddenPanelHost = nullptr;
    std::string m_RavenDockLayoutPath;

    struct HiddenDockPanel
    {
        UIElement* Content = nullptr;
        std::uint64_t ReturnLeafId = 0u;
        std::string Title;
    };
    std::unordered_map<std::uint64_t, HiddenDockPanel> m_HiddenDockPanels;

    // Scene/Game Viewのoff-screen描画先を利用できる場合だけ有効です。
    // Editorの選択・Command履歴等はこの値と分離し、描画未対応BackendでもLayerを登録できます。
    bool m_ViewportRenderingEnabled = false;
    // Scene描画をExplicit RuntimeのSnapshotで行う場合にtrueです。Targetの扱いは変わりません。
    bool m_ExplicitViewportRenderingEnabled = false;
};

} // namespace Raven
