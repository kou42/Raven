# Raven 脱ImGuiロードマップ

最新の検証記録: [Phase 7 Windows自動検証（2026-11-03）](RAVEN_IMGUI_PHASE7_VALIDATION.md)。
VulkanのSDR色出力をUNORM Attachmentへ統一し、Scene/UIが明るくなる差を修正。
通常UNORMとmutable SRGB fallbackのGPU参照色・Resize検証、Debug/Releaseビルド・回帰を確認。
Releaseの3 Backend MainとVulkan補助3 Windowで表示を再確認。正式性能比較・各30分操作は未完了。
比較用起動モード `--editor-backend-comparison` と固定5 Entity Sceneを追加。
PipelineのRaster/Depth/Blend設定も比較用Profileへ共通化し、Debug/Releaseビルド・CPU回帰を再確認。
2026-11-03の中断再開後、最終版DX12/VulkanのMain表示・CSV採取・正常終了を確認した。
3 Backendの起動Manifest一致、Scene/Game表示、補助3 Window、数値編集・Undo/Redo、CSV採取・正常終了を確認。
固定Scene導入時に検出したVulkanの出力色差は、後続の承認済み色出力修正で対応した（上記記録参照）。
正式性能Baseline・各30分操作・DPI別回帰は引き続き未完了。詳細と参考値は上記検証記録へ保存した。
Backend比較・長時間操作に着手し、検証用CSV集計/プロセス監視と手順書を追加した。
OpenGL Main最小化時の終了Blockerは追加承認後に修正。待機をBackend共通化し、
Debug/Release通常・CPU UI、Debug Frame Self Test、Release OpenGLの補助3 Window保持中の
最小化/復帰3回と復帰後の編集・履歴・正常終了を確認した。
通常起動のOpenGL/DX12でEntity数・Scene色にも差があるため正式性能比較は未成立。
Debug/Release通常・CPU UI、Release 3 Backend GPU回帰は成功。各30分操作とDPI確認は未完了。
手順: [Phase 7 Backend比較・長時間操作](../../docs/phase7-backend-comparison.md)。
通常起動の共有RuntimeUIFont未注入とDock Tabへの未伝播を修正し、OpenGL Releaseで文字表示を確認。
Tab本文の残り領域への配置とStatistics Scroll追従、Fluid Debugの背景を修正済み。
OpenGL Releaseで本文表示・選択・記録の開始/停止/非表示継続/CSV保存を確認し、参考性能CSVを採取。
通常起動のClipboard接続とEditor履歴Shortcutを修正し、Transformの貼り付け・確定・Undo/Redoも実機確認済み。
補助Window実操作、他Componentの網羅的操作、Backend/DPI別比較は継続検証が必要。
Drag開始座標の保持と補助Contextの履歴配送を修正し、Debug/ReleaseのCPU回帰・通常ビルドは成功。
RootのViewport寸法、入力provider寿命、Inspectorの現在Context参照、OpenGL Coreのstate復元を修正。
OpenGL Releaseで補助Window本文、編集・Clipboard・Undo/Redo、3回のClose復帰とResize、正常終了を確認。
Debug/Release CPU・通常ビルド、共有Contextのpixel readback GPU回帰は成功。
補助Windowを開いたまま終了する配置保存も対応済み。OpenGL ReleaseでScene/Game/Inspectorの3 Windowを
開いたまま終了し、再起動後のTab順序・Game選択・非表示Panel維持と正常終了を確認した。
DX12補助Windowも共有Device/QueueとWindow別SwapChainへ接続済み。Debug/Release GPU回帰、
Release実機のInspector編集・Undo/Redo・Close復帰・Resize、Scene/Game同時分離と終了/再起動を確認。
Mainの寸法変更がSwapChainへ届かない問題も修正し、最大化後の全Panel表示を確認した。
Vulkan補助Windowも共有Instance/Device/QueueとWindow別Surface/SwapChainへ接続済み。
Debug/Release GPU回帰とRelease実機の編集・履歴・Close復帰・複数Window・Resize・終了/再起動を確認。
Main Resize後の無効Viewport参照を避け、再生成待ちFrameを描画完了へ計上しないよう修正した。
Debug/Release通常ビルド・CPU UI、Debug Allocation計測CPU、OpenGL GPU統合は成功。
長時間操作・Multi-Viewport実操作・Backend/DPI別性能Baselineは未検証のため、Phase 7の未完了チェックは維持する。

最終更新: 2026-11-03

対象: Raven Editor / Debug UI / Dear ImGui統合

関連文書: [`RAVEN_UI_ROADMAP.md`](RAVEN_UI_ROADMAP.md)、[`RAVEN_UI_PHASE2_TEST_AUDIT.md`](RAVEN_UI_PHASE2_TEST_AUDIT.md)、[`RAVEN_UI_PHASE4_TEST_AUDIT.md`](RAVEN_UI_PHASE4_TEST_AUDIT.md)

## 1. 目的

Dear ImGuiが担っているEditorとDebug UIをRaven UIへ段階的に移行し、最終的に次の依存を削除する。

- `Raven/ImGui/ImGuiLayer.*`
- `Layer::OnImGuiRender()`
- Raven側コードからの`imgui.h`および`ImGui::*`参照
- Visual StudioプロジェクトからのDear ImGui core / GLFW backend / OpenGL3 backend
- `vendor/imgui` submoduleと`imgui.ini`

脱ImGuiは、単にWidget呼び出しを置換する作業ではない。現在Dear ImGuiが暗黙に提供しているFrame管理、入力Capture、Window、Docking、Panel状態、Clip、Texture表示、Popup、Keyboard NavigationをRaven側の明示的な責務へ移す作業として扱う。

本書はRaven UI自体の機能追加順を扱う`RAVEN_UI_ROADMAP.md`とは役割を分け、既存Editorをどの順序で移行し、どの条件でDear ImGuiを削除できるかを定義する。

## 2. 完了の定義

次のすべてを満たした時点を「脱ImGui完了」とする。

- OpenGL / DirectX 12 / Vulkanの対応対象BackendでEditorとDebug UIがRaven UIだけで動作する。
- Scene View、Game View、Entity Picking、Gizmo、Hierarchy、Inspector、Statistics、Animation Debug、各Debug OverlayがRaven UIで利用できる。
- Dock layoutの保存・復元、Tab移動、補助OS Windowへの分離・復帰がRaven UI経路で動作する。
- Mouse / Keyboard / Clipboard / IME / DPI / Focus / Captureの回帰テストを通過する。
- `rg "ImGui|imgui"`のRaven製品コード・project設定・通常ビルド対象での結果が0件になる。移行記録内の文言は除外してよい。
- Dear ImGuiを外した状態で通常ビルド、Raven UI CPUテスト、GPU統合テスト、主要Editor操作のSmoke Testが成功する。
- Dear ImGui無効時専用のfallbackや二重入力経路が残っていない。

## 3. 現在の構造

### 3.1 すでに利用できるRaven UI基盤

2026-10-09時点のコードでは、脱ImGuiに必要な土台の多くがすでに存在する。

- `UIContext`がRetained Tree、Layout、Hit Test、Mouse Capture、Keyboard Focus、IME、Popup、Drag & Drop、Frame DrawListを管理する。
- `UIDrawList`と`UIRenderer`がCPU側UI表現とGPU Backendを分離する。
- `OpenGLUIRenderer`と`ExplicitUIRenderer`により、OpenGL / DirectX 12 / VulkanのUI描画経路がある。
- Button、Checkbox、Slider、InputText、InputNumber、ComboBox、TreeView、Table、Tab、Window、Scroll、Tooltip等のWidgetがある。
- `UIDockSpace`がSplit、Tab移動、Dock Preview、Layout保存・復元を扱う。
- Main Windowと補助Windowごとに`UIContext`を持つMulti-Viewport経路がある。
- `UIImmediateContext`が安定IDを使ってRetained Widgetを再利用し、Debug UI向けのImmediate風APIを提供する。
- `RavenUITest`と`RavenUIGPUTest`の独立した検証入口がある。

したがって、今後の中心課題は新しいUI基盤をもう一つ作ることではなく、Editor固有責務をRaven UIへ接続し、並行経路を安全に収束させることである。

### 3.2 現在のDear ImGui依存

コード検索上、Dear ImGuiのLifecycleまたはAPIへ触れるRaven側ファイルは17ファイル、`ImGui::*`呼び出しは約529箇所ある。数値はこの文書作成時点の目安であり、進捗判定では毎回再集計する。

| 領域 | 現在の責務 | 主な移行上の注意 |
| --- | --- | --- |
| `Application` / `ImGuiLayer` | Context生成、GLFW/OpenGL backend、Frame Begin/End | Raven UI Frameと二重管理。Explicit BackendではImGuiを生成しない |
| `EditorLayer` | DockSpace、Menu、Scene/Game View、Panel表示制御 | 移行の中心。Framebuffer表示と入力座標変換が高リスク |
| Scene Hierarchy | Entity一覧、展開、選択、名称変更 | Scene寿命、Entity generation、Command Historyとの境界が重要 |
| Inspector | Component編集 | 編集中値、確定条件、Undo/Redo、破棄済みEntity参照に注意 |
| Statistics | Profiler、Renderer、Physics統計 | 表示量が多い。Snapshot化しやすく先行移行に向く |
| Animation Debug | Animator状態・操作 | Runtime参照をPanelへ所有させない |
| Gizmo | 描画、Hit Test、Drag操作 | Viewport座標、行列積順、Mouse Capture、Undo確定が高リスク |
| Character / Fluid Debug Overlay | Runtime調整・診断 | Debug専用。`UIImmediateContext`へ移しやすい |

### 3.3 現在のFrameと入力の流れ

現在は概ね次の順序で動作する。

```text
Window Event
  -> Application
  -> Raven UIContext
  -> 未処理ならLayerを後積み優先で伝播

Application Frame
  -> Raven UI Immediate宣言
  -> Raven UIContext::BeginFrame
  -> Scene Update / Render
  -> Layer Update / Render
  -> ImGuiLayer::Begin
  -> Layer::OnImGuiRender
  -> ImGuiLayer::End
  -> Raven UIContext::EndFrame
  -> Present
```

Raven UIは現在ImGuiより後にOverlayとして描画される。移行期間に両方のUIを同じ位置へ表示すると、描画順だけでなく入力所有権も曖昧になる。各機能は「ImGui版またはRaven版のどちらか一方だけを有効にする」切替単位を持ち、同一領域で両方を操作可能にしない。

## 4. 目標アーキテクチャ

```text
Application / WindowManager
  |- Window Event、Frame、DPI、IME、Clipboard
  |- WindowごとのUIContext / UIRenderer
  `- Editorの具体的なPanelを知らない

EditorLayer
  |- Editor selection / Camera / Command History
  |- Editor UI Root / DockSpace / Workspace状態
  |- Scene View / Game ViewのRenderTarget接続
  `- Panel Presenterへ必要な非所有参照を渡す

Editor Panel
  |- Model / Snapshot: Runtimeから読む表示用データ
  |- Action / Command: Runtimeへ返す操作
  `- Raven UI View: Widget生成・更新だけを担当

Raven UI
  |- UIContext: Lifetime、Layout、Focus、Input
  |- UIDrawList: API非依存描画要求
  `- UIRenderer: Backend固有描画
```

重要な境界は次のとおりとする。

- `Application`へEditor固有WidgetやPanel分岐を追加しない。
- PanelはScene、Entity、Animator、PhysicsWorld等を所有しない。FrameごとのSnapshotまたは検証可能な非所有参照を受け取る。
- 編集操作は既存の`EditorCommandHistory`とCommand型を通す。UI callbackからRuntime値を無制御に直接変更しない。
- Scene View / Game ViewはGPU API固有Texture IDをWidgetへ渡さない。Raven UIのImageがEngine側TextureまたはRenderTarget Viewを参照し、`UIRenderer`がBackend Resourceへ解決する。
- Gizmoの計算・Hit Test・Drag stateはUI描画APIから分離し、Raven UIは入力領域と描画結果の提示だけを担当する。
- Runtime向けUIとEditor向けUIは、同じ基盤を利用してもRoot、Render Target、入力対象を明示的に分ける。

## 5. 移行原則

1. 小さいDebug UIから移し、最後にViewportとEditor shellを移す。
2. Panelごとに表示データと操作をImGui呼び出しから先に分離する。
3. 1つの機能に2つの書き込み経路を常設しない。比較期間中も操作可能なのは片方だけとする。
4. 既存Safety Check、Scene寿命検証、Entity generation検証、Undo/Redoを維持する。
5. OpenGLだけで完了判定しない。Raven UIの利点であるRHI非依存性を維持する。
6. 移行のためだけにImGui互換APIをRaven UI上へ丸ごと再現しない。Debug UIはImmediate風API、EditorはRetained WidgetとPresenterを使い分ける。
7. 各Phaseは「コードがある」ではなく、テストと実操作のExit Gateを満たして完了とする。

## 6. 実装フェーズ

### Phase 0: Baseline固定と移行スイッチ

目的: 移行中の比較、切り戻し、依存数の計測を可能にする。

- [x] ImGui依存ファイル数、API呼び出し数、project参照、実行時生成条件を`scripts/measure-imgui-dependencies.ps1`で再計測できるようにする。
- [x] Editor UI Backendを`DearImGui` / `RavenUI` / 比較用`Dual`から選べる`EditorUIBackend`へ集約する。
- [x] `Dual`では`EditorLayer::PanelUIOwnership`によりPanel単位の所有Backendを明示し、同一Panelを両方から編集可能にしない。
- [x] Scene選択、Component編集、Dock layout、Viewport操作の現行Smoke Test手順を`docs/imgui-migration-test-scene.md`へ記録する（2026-10-10時点の実環境実施結果は未取得）。
- [x] CPU/GPU UIテストと通常DebugビルドのBaseline結果を`docs/imgui-migration-test-scene.md`へ保存する（通常Debug成功、CPU実行失敗、GPUコンパイル失敗。失敗内容は継続課題として明記）。

Exit Gate:

- 同じ実行ファイルでPanel単位の移行状態を識別できる。
- 切替設定がRuntime SceneやAsset固有設定へ混入していない。
- ImGui無効であるExplicit Backendの現状挙動を壊していない。

### Phase 1: Editor移行に不足する共通部品を確定

目的: Panel移植中に場当たり的なWidgetやBackend依存を増やさない。

- [x] Menu Bar / Menu / Menu Item、Collapsible Section、Separator等、Editor shellとInspectorに必要な最小Widgetを棚卸しする（`docs/raven-editor-ui-common-parts.md`）。
- [x] `UIImmediateContext`に追加するものとRetained Widgetとして追加するものを分類する（`docs/raven-editor-ui-common-parts.md`）。
- [x] Scene/Game View用Imageに`UITextureView`を追加し、RenderTarget参照、UV向き、Aspect Fit、Clip、DPI/Texture Pixel変換を定義する（契約は`docs/raven-ui-render-target-image-contract.md`）。
- [x] Editor向けShortcut routingを定義し、Popup、Text入力、Gizmo、Viewport、Panel、Globalの優先順位を`EditorShortcutRouter`へ集約する。
- [x] `UIContext::GetInteractionState()`でHover / Focus / Active / CaptureをPanelまたはViewport単位で問い合わせられるようにする。
- [x] Dock layoutのversion、既定配置、Primary→Backup→既定配置のfallback、旧`imgui.ini`から移行しない初期化方針を定義する（`docs/raven-editor-dock-layout.md`）。
- [x] Editor共通Styleを`UITheme::Editor`へ追加し、Menu / Collapsible Section / Separatorの共通寸法・装飾色を集約する。

Exit Gate:

- 仮のEditor shell内に、Menu、Dock Pane、Table/Tree、Input、RenderTarget Imageを並べられる。
- OpenGL / DirectX 12 / VulkanでTexture参照がUI Coreへnative handleを漏らさない。
- FocusとCaptureの自動テストがある。

### Phase 2: 小規模Debug Overlayの移行

対象候補:

- [x] `CharacterPositionDebugOverlayLayer`
- [x] `CharacterLocomotionDebugOverlayLayer`
- [x] `FluidBuoyancyDebugOverlayLayer`
- その他、値表示・Checkbox・Slider中心のDebug UI

方針:

- 毎Frameの診断値だけで完結するOverlayは`UIImmediateContext`を第一候補にする。移動・Resize・Scrollや複数の連続操作状態を持つ既存3 HUDは、LifetimeをWidget Treeへ集約するRetained UIとして移行済み。
- Runtime設定と一時的な表示状態を分離する。
- Overlay LayerはSceneを所有せず、Active Scene変更時に参照を再解決する。
- 移行済みLayerから`OnImGuiRender()`と`imgui.h`依存を削除する。

Exit Gate:

- 対象Overlayの表示・操作・Scene切替後の再接続がRaven UIで動作する。
- UIを非表示にした際に不要なRuntime処理やDraw Commandを発行しない。
- 移行対象のImGui API参照が0件になる。

### Phase 3: 読み取り中心Panelの移行

優先順:

1. Statistics
2. Animation Debugの読み取り部分
3. Animation Debugの操作部分

方針:

- [x] StatisticsのRuntime、Profiler、Renderer、Physics、Astroデータを`StatisticsSnapshot`へまとめる。
- [x] StatisticsをRaven UI Panelへ接続し、Dual / Raven UIモードの表示所有権をRaven UIへ移す。
- [x] AnimationのState Machine、Locomotion、Trajectory、Bone診断データを`AnimationDebugSnapshot`へまとめる。
- [x] Animation Debugの読み取り専用Raven UI Panelを追加し、Raven UIモードへ接続する。
- [x] Animation DebugのMode切替ActionをRaven UIへ移し、Dualモードの所有権をRaven UIへ切り替える。
- [x] `UITable`の外部DataSourceと可視行範囲による仮想化を用意し、100万行でもWidgetや文字列を全件生成しない。
- [x] StatisticsのFrame Timing、Physics、CPU Profilerで「値なし」「無効」「前Frameの値」を区別して表示する。
- [x] CPU ProfilerのEnabled切替を明示的Actionへ分離し、ImGui版とRaven UI版で共有する。

Exit Gate:

- ImGui版と同じ診断項目を表示し、数値が同一FrameのRuntime状態と一致する。
- Profiler無効時、Sceneなし、Animationなしでも安全に表示できる。
- 大量行でCPU時間とDraw Command数を計測し、許容上限を記録する。
  - Debug x64の自動テストでは100万行の`UITable`を対象に、1 Frame 50ms以内、セル問い合わせ3回以内、Draw Command 8件以内を回帰上限とする。

### Phase 4: Scene HierarchyとInspectorの移行

目的: Editorの選択・編集フローをRaven UIへ移す。

- [x] Scene Hierarchy用View Modelを作り、Entity ID / Generation / 親子関係 / 表示名をSnapshot化する。
- [x] 選択状態は`EditorLayer`に一元化し、Hierarchy、Inspector、Viewport、Gizmoで共有する。
- [x] Create / Delete / Rename / Reparentを既存または追加のEditor Commandへ接続する。
  - [x] Createを既存`CreateEntityCommand`へ接続する。
  - [x] Renameを既存`RenameEntityCommand`へ接続し、Enter / Focus喪失時に1 Commandとして確定する。
  - [x] DeleteのComponent復元SnapshotとCommandを追加する（標準8種のComponentを対象とし、未知のComponentは削除を禁止。Undo時の新Generation割当と履歴Handle再割当を回帰テストで確認）。
  - [x] 親子関係の正規Runtimeデータを定義してReparent Commandへ接続する（RelationshipComponent、Scene API、ReparentEntityCommand、Hierarchy Snapshot、Raven UI Drag/Drop、循環防止、Undo/Redoを回帰テストで確認）。
- [x] InspectorのComponent表示をSection単位へ分け、UIコードとComponent変更処理を分離する（Raven UI読み取り表示をSnapshot境界で追加。編集Actionは次項で移行）。
- [x] 連続値編集は「Drag中Preview」と「操作完了時のCommand確定」を分ける。
  - [x] Raven UI版Transform数値入力をPreviewとEnter / Focus喪失時の1 Command確定へ分離する。
  - [x] Raven UI版Camera Projection入力を`SetPerspective()`経由のPreviewと1 Command確定へ分離する。
  - [x] Camera Primary、RigidBody、ColliderのRaven UI編集Actionを接続する（PrimaryはScene全Camera状態を復元する専用Command、連続値はPreviewと1 Command確定、型・boolは即時Commandとして実装）。
- [x] Entity破棄、Scene交換、Index再利用時に選択と編集中状態を破棄する。
- [x] Hierarchy Drag & Dropへ循環防止、同一親内移動、Undo/Redoを接続する。

Exit Gate:

- Entity選択、Rename、Transform編集、Component編集、Undo/Redoが一致する。
- Scene変更、Entity削除、Undoによる復元後もdangling参照を保持しない。
- Text入力中のShortcut、IME確定、Focus移動が期待どおり動作する。

### Phase 5: Scene View / Game View / Gizmoの移行

このPhaseは最も不具合影響が大きいため、機能を分割して進める。

#### 5.1 Viewport表示

- [ ] Scene ViewとGame ViewのFramebufferをRaven UI Imageへ表示する。
  - [x] OpenGL FramebufferのColor Attachmentを`Ref<Texture>`でRaven UIへ接続する。
  - [x] DirectX 12 / VulkanのEditor用off-screen RenderTargetを`RHITexture`で接続する。
    - [x] Backend共通の`RHIOffscreenRenderTarget`契約とDevice / Command Listの拡張口を追加する。
    - [x] Raven UI Viewport PanelがColor Attachmentの`Ref<RHITexture>`を直接保持・表示する。
    - [x] DX12 / Vulkanのnative RenderTarget生成、状態遷移、Scene描画を接続する。
      - [x] DX12のRGBA8 Color + D32 Depth、RTV / SRV、描画前後Barrierを実装する。
      - [x] DX12 Explicit RuntimeでScene/Game Viewの描画SnapshotをTargetへ記録する。
      - [x] VulkanのImage / ImageView / Framebuffer、Layout遷移を実装する。
- [x] 論理DIP、Framebuffer Pixel、RenderTarget Pixelの3座標系を明記して変換する。
- [x] OpenGLの上下反転をWidgetへ直書きせず、Texture ViewまたはRenderer側の規約で扱う。
- [x] Resizeは0サイズ、最小化、DPI変更、1Frame遅延を安全に処理する。

2026-10-18時点で、OpenGLのRaven UI / Dual経路にScene ViewとGame Viewを接続した。
`EditorViewportGeometry`がWindow論理座標と実Framebuffer寸法からRenderTarget Pixel数を算出し、
`EditorViewportRavenPanel`が`UITextureOrigin::BottomLeft`付きの`UITextureView`へColor Attachmentを渡す。
Explicit Backend向けには`RHIOffscreenRenderTarget`が寸法不変TargetとSample可能なColor Attachmentの所有境界を定義し、
`EditorViewportRavenPanel`はTopLeft原点の`Ref<RHITexture>`をnative handleへ変換せず表示できる。
DX12は同じColor ResourceへRTVとSRVを作り、同一Command List内でSwapChain Passを一時停止して
`PIXEL_SHADER_RESOURCE`と`RENDER_TARGET`を往復できる。ResizeではTarget全体を交換し、旧Targetは
UI DrawListとFrame Fenceの参照が完了するまでContextが保持する。
DX12 RuntimeはMain SceneのQueueをEditor再描画前にSnapshot化し、Scene View / Game Viewを別Snapshotとして保持する。
同一Command List内でSwapChain Passを一時停止して各off-screen Targetへ描画し、TargetをSampling可能状態へ戻した後に
Raven UIをSwapChainへ描画する。Target ResizeはRef全体の交換とFrame Fence保持を維持する。
VulkanはSwapChainと互換なColor形式のImage / ImageView / SamplerとD32 Depth、Framebufferを生成し、
同一Command Buffer上で`SHADER_READ_ONLY_OPTIMAL`と`COLOR_ATTACHMENT_OPTIMAL`を往復する。
off-screen描画中だけSwapChain RenderPassを中断し、LOAD互換RenderPassでMain SceneのColor / Depthを保持したまま
Raven UI描画へ復帰する。TargetはFrame FenceまでContextが保持し、SwapChain Resize時は借用RenderPassより先に
native FramebufferとColor Textureを無効化して、Editor側が次Frameに新Targetへ交換する。
DX12 / Vulkan実機Smoke Testが未完了のため、Phase 5.1のExit Gateは未達である。

#### 5.2 PickingとCamera入力

- [x] Imageの実表示矩形からPicking Attachment座標へ正規化変換する。
- [x] LetterboxやPaddingがある場合は映像外Clickを除外する。
- [x] Scene ViewのHover / Focus中だけEditor Camera入力を許可する。
- [x] Raven UIが消費した入力をRuntime Sceneへ伝播しない。

2026-10-18時点で、`EditorViewportInputRegion`が`UIImage`のAspectFit実表示矩形を使い、
OpenGL Color Attachmentと同寸のPicking Attachment Pixelへ左上UI座標を変換する。
Letterbox ClickはEditor UI内で消費しつつPicking対象外とし、実映像上の操作だけがFocusと
Mouse Captureを取得する。Editor CameraのInput pollingはScene ViewのHoverとFocusが両方成立する
場合だけ有効化し、Navigation KeyのCore EventとViewport Mouse EventはRuntimeへ伝播させない。

2026-10-22時点で、DX12 / Vulkanの非同期Readback実装に先立ち、通常Renderer Queueから
Camera別のExplicit描画SnapshotまでEntityIndexを値で保持する経路を追加した。GenerationはGPUへ
固定せず、Readback完了時にActive Sceneの正規データから再取得する。共通off-screen Targetには
Scene ViewだけがPicking Resourceを要求する設定と、連続Click・Resize・Scene交換で古い結果を
適用しないSequence付き非同期Mailbox契約を追加した。この共通境界追加時点ではDX12 / Vulkanの
整数Attachment、描画出力、Fence完了後Readbackは未実装であり、次の変更へ分割した。

同日、DX12 Scene ViewへR32_SINT Picking Attachment、EntityIndex専用Pixel Shader、通常Color描画済み
Depthを再利用するPicking Passを追加した。要求PixelだけをSwapChain frame slot別Readback Bufferへ
コピーし、そのslotのFence待機後にCPUへ公開するため、Click時のGPU同期停止を発生させない。
Resizeや新しいClickより古いSequenceは共通Mailboxで破棄する。Debug x64ビルドとCPU Self Test、
DX12 Editorの短時間起動は成功したが、実際のScene View Clickによる選択一致、Resize中の連続Click、
Debug Layer上でPicking Passが発行された場合の実機確認は未完了である。Vulkan実装も継続する。

#### 5.3 Gizmo

- [x] Translate / Rotate / Scaleの状態機械と描画生成をImGui DrawListから分離する。
- [x] Gizmo primitiveはRaven UI DrawListまたはEditor debug primitive rendererへ出力する。
- [x] 軸Hit Test、Drag plane、World/Local座標、Transform積順をテスト可能な計算へ分ける。
  - [x] 軸Hit Test、World/Local座標、RotationのQuaternion積順をUI非依存関数へ分離する。
  - [x] TranslateをScreen投影軸方式からCamera RayとDrag Planeの交点方式へ移行する。
- [x] Drag開始時のTransformを保持し、Drag完了時に1つのUndo Commandとして確定する。
- [x] GizmoがMouseをCaptureしたFrameはEntity PickingとCamera操作を抑止する。

2026-10-18時点で、Raven UI経路は`EditorTransformGizmoController`がTranslate / Rotate / Scaleの
状態、Hit Test、Snap、World / Local空間、Preview、Commit / Cancelを所有する。
ControllerはGPUやWidgetを参照せずViewport local座標のPrimitive Snapshotを生成し、
`EditorGizmoOverlay`がRaven UIのPolygon / Circle / Rectへ変換する。Viewport入力領域はGizmoを
Pickingより先に判定し、Drag中はMouse Captureを保持してEditor CameraとRuntimeへの伝播を止める。
既存Dear ImGui経路は比較・fallback用として維持している。Translateの操作量はCamera Rayと、選択軸を
含みCamera視線に正対するDrag Planeとの交点差から求める。Camera視線と選択軸がほぼ平行で安定した
Drag Planeを構成できない退化ケースのみ、従来のScreen投影軸方式へfallbackする。

Exit Gate:

- 3 BackendでScene/Game Viewが正しい向き・Aspect・Clipで表示される。
- Window resize、Dock resize、別DPI Monitor移動、補助Window分離後もPicking位置が一致する。
- Gizmoの3 Mode、Undo/Redo、Entity削除、Scene交換、Focus喪失を確認する。

### Phase 6: Editor shellとDockingの切替

目的: ImGui DockSpace、Menu Bar、Window visibility管理をRaven UIへ置き換える。

- [x] `EditorLayer`所有のEditor UI Rootと`UIDockSpace`を正式経路にする。
- [x] Scene View / Game View / Hierarchy / Inspector / Statistics / Animation DebugをDock Tabとして登録する。
- [x] View MenuからPanel表示状態を一元管理する。
- [x] 既定レイアウトをコードまたはversion付き設定として定義する。
- [x] Layout保存は一時ファイル、置換、backup、破損時fallbackを利用する。
- [ ] Tab切り離し、補助OS Window、Close時の元Pane復帰をEditor実データで検証する。
- [x] Panelの表示状態とPanel内部状態を分け、Layout再構築でRuntime編集状態を意図せず失わない。

2026-10-20時点で、Raven UIモードの`EditorLayer`がMain Window全体のEditor Root、View Menu、
`UIDockSpace`を所有し、6つの既存Raven Panelをversion付きLayoutのTab Contentへ移す経路を追加した。
View Menuで非表示にしたPanel Contentは非表示Hostへ所有権を退避し、Inspectorの編集中値や
Panel内部選択を破棄せず同じInstanceを元Paneへ戻す。終了時は現在の表示状態を含むSnapshotを、
一時ファイル、Primary置換、Backupの既存保存契約で`RavenEditorDock.layout.json`へ保存する。
2026-10-20時点では、Tabの外側Dragから`Application::RequestDetachDockTabToNewWindow()`を呼ぶ接続と、
Editor実データを使った補助Windowの実機検証が未完了だった。

2026-10-22時点で、Tab HeaderのDock外Releaseを`UIDockSpace`の切り離し要求へ変換し、
`EditorLayer`から既存のFrame境界予約APIへ接続した。Window生成に成功した場合だけ同じPanel Contentを
補助Windowへ移譲し、Close時は既存の復帰経路で元Paneへ戻す。Dock内Releaseでは切り離さず、
Window生成前は元Contentを保持するCPU回帰テストを追加した。Editor実データを使った補助Windowの
切り離し・Close復帰の手動Smoke Testは未完了のため、チェック項目とExit Gateは継続する。

Exit Gate:

- ImGui DockSpaceを生成せず、Raven UIだけでEditor全体を操作できる。
- 初回起動、再起動、破損Layout、Monitor間移動、補助Window Closeを確認する。
- Menu、Shortcut、Dock Drag、Viewport Dragの入力優先順位が一意である。

### Phase 7: Raven UIを既定経路にして安定化

- [x] 通常Editor起動をRaven UI既定にする。
- [x] Dear ImGui経路は明示的な緊急fallbackだけに限定し、新機能追加を停止する。
- [ ] 少なくとも複数の通常開発セッションで、Editor操作、Scene切替、長時間実行、Multi-Viewportを確認する。
- [ ] CPU Frame時間、UI Draw Command、Vertex/Index、Texture切替、Allocationを計測する。
- [ ] Debug/Release、OpenGL/DirectX 12/Vulkan、100%/高DPIで回帰確認する。
- [ ] ImGui版との機能差を一覧化し、削除を妨げる差分だけを解消する。

機能差棚卸し（2026-10-22）:

| 領域 | Raven UIの状態 | ImGui削除への影響 | 対応 |
| --- | --- | --- | --- |
| Editor shell / View Menu / Dock保存 | 移植済み | なし | Raven UIを既定経路として継続検証 |
| Scene / Game View、Picking、Camera、Gizmo | 実装済み、3 Backend実機確認待ち | 実機検証完了まで削除不可 | Backend / DPI別Smoke Testを継続 |
| Statisticsの集計Scope / Counter / Raw Scope | 移植済み | なし | Raw Scopeを仮想化Tableへ追加 |
| StatisticsのSoftBody / Fluid専用比較表示 | 汎用Scope / Counterから値は確認可能、専用表示は未移植 | 診断の利便性差。機能欠落ではない | fallback利用実績を見て移植要否を判断 |
| Animation Debug / Hierarchy / Inspector | 移植済み | なし | Snapshot / Command共通経路を維持 |
| Tab切り離し / 補助Window復帰 | 実装済み、Editor実データ確認待ち | 実機検証完了まで削除不可 | Phase 6 Smoke Testへ持ち越し |

Exit Gate:

- fallbackを使わず主要な開発作業を完遂できる。
- Crash、入力不能、Layout消失、編集結果不一致の既知Blockerが0件である。
- Performance予算を超える場合は、Phase 8前に原因と対策を記録する。

### Phase 8: Dear ImGuiの完全削除

2026-11-11の事前スモークで、通常Game Sceneの選択・編集・Undo/Redoと補助Inspectorの復帰を3 Backendで確認した。
Vulkanで検出したTitle遷移時の描画準備エラーを修正し、3 BackendでGame → Title → Gameを確認した。
OpenGLでTitle表示中に直前のScene View映像が残る点は表示上の残課題として記録した。
詳細は `RAVEN_IMGUI_PHASE7_VALIDATION.md` を参照。

削除順は依存の外側から行う。

1. [x] 各Layerの`OnImGuiRender()` overrideを削除する。
2. [x] `Layer::OnImGuiRender()`を削除し、必要ならRaven UI向けの明示的Lifecycle名へ置き換える。
3. [x] `Application`のImGui Frame Loop、`m_ImGuiLayer`、`EnableDearImGui`を削除する。
4. [x] `Raven/ImGui/ImGuiLayer.h/.cpp`を削除する。
5. [x] `.vcxproj` / `.vcxproj.filters`からImGui source、include path、Filterを削除する。
6. [x] `vendor/imgui` submoduleと`.gitmodules`の該当設定を削除する。
7. [x] `imgui.ini`と移行専用fallback設定を削除する。
8. [x] コメント、ドキュメント、テスト名に残る古い前提を更新する。
9. [x] `Root/Root/Raven`以下の構成変更に合わせて`structure.txt`を更新する。

Exit Gate:

- `rg -n --glob '!*.md' "ImGui|imgui" Root/Root/Raven Root/Root/main.cpp Root/Root/Root.vcxproj Root/Root/Root.vcxproj.filters`が0件である。
- submoduleを取得しない新規checkoutからConfigure / Buildできる。
- Raven UI CPUテスト、GPU統合テスト、通常アプリ、Editor Smoke Testが成功する。
- Debug/Releaseの生成物にImGui objectやsymbolが含まれない。

2026-11-12: 実装・依存削除と自動回帰を確認。検証範囲と未確認事項は検証記録末尾を参照。
Phase 7の正式性能Baseline・長時間検証はユーザー方針により保留を維持する。

## 7. 推奨するPR分割

1つの巨大PRにせず、原則として次の単位に分ける。

1. 移行スイッチとBaseline計測
2. 不足Widget / Editor Style / RenderTarget Image契約
3. Character / Fluid等のDebug Overlay
4. Statistics Panel
5. Animation Debug Panel
6. Scene Hierarchyの表示と選択
7. Hierarchy編集とUndo/Redo
8. Inspectorの読み取り表示
9. Inspector編集とUndo/Redo
10. Scene/Game View表示
11. PickingとEditor Camera入力
12. Translate / Rotate / Scale Gizmo
13. Editor DockSpace / Menu / Layout永続化
14. Raven UI既定化と安定化
15. ImGui Runtime・project・submodule削除

各PRでは、対象機能のImGui依存を削除できるなら同じPR内で削除する。新旧実装を長期間二重保守しない。

## 8. テスト戦略

### 8.1 CPU自動テスト

- Layout、Clip、Hit Test、Focus、Capture、Popup、Drag & Drop、Docking。
- Entity selectionのGeneration検証とScene交換。
- Viewport座標変換。DIP、Framebuffer Pixel、RenderTarget Pixel、上下反転を組み合わせる。
- Gizmo Hit TestとTransform計算。World/Local、親Transformあり、非一様Scaleを含める。
- Inspector編集のCommand生成、連続編集の集約、Undo/Redo。
- Layout JSONのversion、破損、backup、上限サイズ、未知Panel。

### 8.2 GPU統合テスト

- Font Atlas、Image、RenderTarget Texture、Scissor、Blend、Texture切替。
- OpenGL / DirectX 12 / Vulkanで同じ`UIDrawList`が描画できること。
- Scene ViewとUIの描画順、Resize後Resource、補助Windowごとの描画Target。
- 可能なら小さな参照画像による向き、Clip、色、DPIの比較。

### 8.3 手動Smoke Test

- 起動、終了、最小化、Resize、Alt-Tab、Focus喪失。
- Scene/Game View切替、Dock resize、Tab移動、補助Window分離・復帰。
- Entity選択、Rename、Transform編集、Component編集、Undo/Redo。
- Gizmo Drag中のViewport外移動、Mouse Up取りこぼし、Escape Cancel。
- Text入力、Clipboard、IME、日本語、Shortcut競合。
- 100%と高DPI、異DPI Monitor間移動。
- Scene切替中のFade / Loading Overlayと入力ブロック。

### 8.4 Performance確認

最低限、次をImGui版Baselineと比較する。

- UI CPU Update / Layout / DrawList生成時間。
- UI Draw Call、Vertex、Index、Texture切替数。
- Frameごとの一時Allocationと最大保持Widget数。
- 大規模Hierarchy、Profiler大量Scope、Table大量行での応答性。

## 9. 主なリスクと対策

| リスク | 影響 | 対策 |
| --- | --- | --- |
| ImGuiとRaven UIの二重入力 | Click貫通、二重編集、Shortcut競合 | Panel単位で入力所有者を1つにし、重なる比較表示を操作不可にする |
| Retained WidgetがRuntime参照を保持 | Scene交換・Entity削除後のdangling参照 | Snapshot、Generation検証、Scene変更通知、Frame境界での再接続 |
| Viewport座標系の混同 | Pickingずれ、Gizmoずれ、上下反転 | DIP / framebuffer / render targetを型または明示関数で分離し数値テストする |
| Inspectorの連続編集 | Undo履歴爆発、途中値の確定 | PreviewとCommitを分け、操作単位でCommandを1つに集約する |
| Docking移行時のLayout消失 | Editor作業性低下 | version付き保存、backup、既定layout fallback、旧形式は読み捨て方針を明示 |
| UI RendererのBackend差 | OpenGLだけ成功しExplicit Backendで欠落 | Widget実装でnative handleを扱わず、各PhaseのExit Gateに3 Backendを含める |
| 大量Retained Widget | CPU・Memory増加 | Tree/Tableの仮想化、Snapshot差分更新、Profiler計測 |
| 一括削除の切り戻し困難 | Editor利用不能 | Phase 7の安定化後に、Runtime・project・submoduleを分割して削除する |

## 10. 直近の推奨作業

2026-11-10にDX12/VulkanのScene Viewへ選択Outlineを接続し、同一Release x64の3 Backendで選択表示、
Game Viewの通常表示、補助Sceneの分離・復帰を実機確認した。
100%のDX12開始時CSVと途中の反復操作を記録した。長時間検証はいったん保留とし、正式Baselineと各Backendの30分反復操作は残項目とする。
詳細は `RAVEN_IMGUI_PHASE7_VALIDATION.md` を参照。

Phase 5.1～5.3の実機Smoke TestとPickingの残項目は以下に示す。

1. OpenGL / DX12 / VulkanでScene/Game Viewの向き、Aspect、Clip、Main Sceneとの同時更新を実機確認する。
2. 100% / 高DPI、Dock / Window / SwapChain Resize、最小化復帰でTarget再生成後の表示を確認する。
3. DX12 Debug LayerとVulkan Validation LayerでState / Layout / RenderPass / Descriptor / Lifetime Errorがないことを確認する。
4. OpenGL Scene ViewでPicking、Letterbox除外、右Mouse Camera、Runtime入力遮断、Gizmoを実機確認する。
5. DX12 / VulkanのScene ViewへPicking ID Attachmentと非同期Readbackを追加する。
   - [x] EntityIndexをExplicit描画Snapshotへ保持し、Sequence付き非同期要求／結果契約をEditorへ接続する。
   - [x] DX12でR32_SINT AttachmentへEntityIndexを出力し、Frame Fence完了後に1 pixelをReadbackする。
   - [x] VulkanでR32_SINT AttachmentへEntityIndexを出力し、Frame Fence完了後に1 pixelをReadbackする。
6. 3 Backend共通のViewport座標・Picking・Gizmo回帰を確認してPhase 5のExit Gateを閉じる。

Phase 4のInspector編集は自動テストまで完了しているが、Raven UIを使った実機操作は未確認である。Phase 5へ進む際も、Viewport表示、入力、Gizmoを同時に置き換えず、座標系と入力所有権を段階ごとに固定する。

## 11. 進捗記録テンプレート

各PhaseまたはPR完了時に、最低限次を追記する。

| 日付 | PR / Commit | 対象 | 削除したImGui依存 | ビルド・テスト | 手動確認 | 残課題 |
| --- | --- | --- | --- | --- | --- | --- |
| YYYY-MM-DD | `feature/...` | Panel名 | file / call数 | 構成と結果 | 操作項目 | 次Phaseへ持ち越す内容 |
| 2026-10-18 | 作業ツリー | Phase 5.1 OpenGL Viewport表示 | DualのScene/Game View表示所有権をRaven UIへ移行 | Debug x64 build成功（PDB無効）、Viewport座標Self Test成功、Raven UI CPU Testは既存Dock保存権限エラーで失敗 | 未実施 | OpenGL実機Smoke Test、Phase 5.2、DX12/Vulkan off-screen RenderTarget |
| 2026-10-18 | 作業ツリー | Phase 5.2 Picking / Camera入力 | Raven UI ViewportがMouseとCamera Navigation Keyを所有 | Debug x64 build成功（PDB無効）、Viewport入力・座標Self Test成功 | 未実施 | OpenGL実機Smoke Test、Phase 5.3 Gizmo、DX12/Vulkan off-screen RenderTarget |
| 2026-10-18 | 作業ツリー | Phase 5.3 Raven UI Gizmo | Translate / Rotate / Scaleの状態・描画・入力をImGuiから分離 | Debug x64 build成功（PDB無効）、3 Modeの操作・Undo、Capture優先度、Capture Cancel、Ray / Drag Plane・軸平行fallback Self Test成功 | 未実施 | OpenGL実機Smoke Test、DX12/Vulkan off-screen RenderTarget |
| 2026-10-18 | 作業ツリー | Phase 5.1 Explicit off-screen共通境界 | RHI RenderTargetの所有・寸法変更時のTarget交換・Color Attachment公開契約とRaven UI表示経路を追加 | Debug x64 build成功（PDB無効）、RHI Texture表示・TopLeft座標・Specification Self Test成功 | 未実施 | DX12/Vulkan native RenderTarget生成、状態遷移、Scene描画、Picking |
| 2026-10-18 | 作業ツリー | Phase 5.1 DX12 off-screen native target | RGBA8 + D32 Target、RTV / SRV、Barrier、SwapChain Pass復帰、Fence Lifetimeを追加 | Debug x64 build成功（PDB無効）、Viewport・Entity Command Self Test成功 | 未実施 | DX12 Viewport別Scene記録、Vulkan native target、Picking |
| 2026-10-19 | `feature/dx12-editor-viewport-snapshots` | Phase 5.1 DX12 Viewport Snapshot | Main / Scene View / Game Viewの描画Snapshotを分離し、RHI TargetとRaven UI Imageへ接続 | 未実施（GitHubコネクタ環境ではMSBuild不可） | 未実施 | DX12実機Smoke Test、Vulkan native target、DX12 Picking |
| 2026-10-19 | PR #309 | Phase 5.1 Vulkan Viewport Snapshot | VkImage / ImageView / Sampler / D32 / Framebuffer、Layout遷移、SwapChain Pass復帰、Fence Lifetime、Resize後Descriptor整理を追加 | Vulkan変更cppのGCC C++17構文コンパイル成功、`git diff --check`成功 | 未実施 | DX12 / Vulkan実機Smoke Test、Explicit Picking ID Attachment |
| 2026-10-20 | 作業ツリー | Phase 6 Editor shell / Docking | Raven UI Editor Root、6 PanelのDock Tab、View Menu表示管理、Layout保存を接続 | Debug x64 build成功（PDB無効）、Raven UI CPU Test成功 | 未実施 | Tab外側Dragから補助Window切り離し、Editor実データでClose復帰を実機確認 |
| 2026-10-22 | 作業ツリー | Phase 6 Tab切り離し接続 | Dock外Releaseを補助Window生成予約へ接続し、同じPanel ContentをClose時に元Paneへ戻す既存経路を利用 | Debug x64通常ビルド成功、Raven UI CPU Test成功 | 未実施 | Editor実データで切り離し・補助Window Close・元Pane復帰を実機確認 |
| 2026-10-22 | 作業ツリー | Phase 7 Raven UI既定化 | 引数なしの通常Editor起動をRaven UIへ変更し、Dear ImGui / Dualを明示引数だけのfallbackへ限定 | Debug x64通常ビルド成功、Raven UI CPU Test成功 | 未実施 | 複数開発セッション、3 Backend、高DPI、性能計測 |
| 2026-10-22 | 作業ツリー | Phase 7 Raven UI性能計測基盤 | 前FrameのUI Build CPU時間、Draw Command、Vertex / Index、Texture切替、DrawListのframe確保回数・確保量・保持容量、現在/最大Element数をStatistics Panelへ追加 | Debug x64通常ビルド成功、Allocation/Elementを含む計測値整合性のRaven UI CPU Test成功 | 未実施 | 実EditorでBaseline採取、DrawList外の一時Allocation、長時間・3 Backend・高DPI確認 |
| 2026-10-22 | 作業ツリー | Phase 7 ImGui機能差棚卸し / Raw Scope | Editor主要機能の差を分類し、Statisticsの呼び出し順・Depth・時間をRaven UI仮想化Tableへ追加 | Debug x64通常ビルド成功、Raw Scope行数を含むRaven UI CPU Test成功 | 未実施 | 3 Backend / DPI、補助Window、専用比較表示の移植要否判断 |
| 2026-10-22 | 作業ツリー | Phase 5.2 Explicit Picking共通境界 | Scene QueueからExplicit SnapshotまでEntityIndexを保持し、Scene View専用設定、Sequence付き非同期Mailbox、EditorのScene/Sequence検証を追加 | Debug x64ビルド成功（Link PDB無効、既存Warningのみ）、Explicit Scene Frame / Editor Viewport Self Test成功 | 未実施 | DX12 / Vulkan整数Attachment、Shader出力、Fence完了後Readback |
| 2026-10-22 | 作業ツリー | Phase 5.2 DX12非同期Picking | R32_SINT Attachment、専用PSO、frame slot別Readback Buffer、Fence後結果公開を追加 | Debug x64ビルド成功（Link PDB無効）、DXIL生成成功、Explicit Scene Frame / Editor Viewport Self Test成功 | DX12 Editor短時間起動成功。Click選択は未確認。Color Clear値をTarget生成契約へ統合 | Vulkan Picking、DX12 Click / Resize / 高DPI実機確認 |

完了報告では「実装済み」「自動テスト済み」「実環境で動作確認済み」を区別する。未検証項目を完了扱いにしない。

### 2026-11-01 Phase 7: UI性能セッション記録

- 実装済み: Statistics末尾のStart / Restart、Stop、Save CSVでMain WindowのUI計測を記録する。
  記録中はStatistics非表示でも採取を継続し、Dock移動でも集計を保持する。Panel Detach時は破棄する。
- UIContextの完了Frame連番をSnapshotへ渡し、同じFrameと古いFrameは重複集計しない。
  全Frameの配列を保持せず、10項目のサンプル数・逐次平均・最大値だけを固定容量で保持する。
- Start / Restartは前回集計を初期化する。Stop後も結果を表示し、CSV保存は停止済み・1サンプル以上に限定する。
  保存先は作業ディレクトリの`RavenUI-recording-<timestamp>.csv`。既存パスは上書きせず失敗を表示する。
- 比較時は同じBackend、Debug/Release、DPI、Scene、Panel配置、操作、計測時間に揃えて別セッションを保存する。
  CSVは`scope,metric,samples,average,max`形式。現状は保存したCSVを外部で比較する。
- 集計範囲はMain WindowのUI Buildと既存DrawList指標のみ。補助Window、GPU時間、DrawList外Allocationは含めない。
  `lifetime_peak_elements`はUIContext生存期間のPeakであり、記録開始後だけのPeakではない。
- 自動検証: 記録の初期状態、開始/停止/再開始、無効値、重複/古いFrame、全10項目の集計、CSV内容、
  上書き拒否、保存失敗を対象とした回帰テストを追加。Linuxで同じ記録テスト関数を抽出して実行し成功。
  PanelのGCC構文確認は既存Base.hの`#if 0`内の矢印文字を除いた一時ヘッダーを使用して成功。
  静的Baselineは既存スクリプト末尾のCRを実行時だけ除去して成功。リポジトリ内の両ファイルは変更しない。
- 未検証: Windows正式ビルド、Raven UI CPUテスト全体、Editor上の記録操作・非表示継続・Dock移動、
  Backend/DPI別Baseline採取、長時間実行。Phase 7の実測・実機確認チェックは未完了のまま維持する。

### 2026-11-01 Phase 7: Windows検証経路と記録Panel回帰

- 実装済み: Windows Build CIにRelease x64の通常アプリビルドとCPU UIテスト実行を追加。
  既存Debug x64ジョブ名・IDは維持し、Debug / Releaseとも成功・失敗時のログを構成別artifactへ保存する。
- 自動テスト追加: 実際の記録ボタンへのKeyboard入力、非表示PanelへのSnapshot供給、別UIContextへの
  Content移譲と元Contextへの復帰、停止後の保存CSV、再開始、Detach / 再Attachの初期化。
- ローカル検証: GCCでCPU UIテスト翻訳単位全体の構文確認成功。
  既存Base.h / ComponentView.hの`#if 0`内の非C++文字列は一時ヘッダーで除去し、
  既存Components.hの型名とメンバー名の衝突は`-fpermissive`で警告として扱った。
  Windows正式ビルド・CPUテスト実行の代替合格とは扱わない。
- 未検証: 追加したWindows CIジョブの実行結果、Panel操作テストの実行、実OS補助Window、長時間実行、
  Backend / DPI別Baseline。実機手順と検証範囲は`CODEX_CLOUD.md`と`Root/Tests/README.md`へ追記。

### 2026-11-01 残実装: Vulkan非同期Entity Picking

- 実装済み: R32_SINT Image / View / Framebuffer、DepthをLOADする専用RenderPass、整数出力Pipeline、
  EntityIndex Push Constant、Frame Slot別のHost Visible + Coherent Buffer、1 pixel Copy、Fence完了後の結果公開。
- 共通RendererのDrawEntityPickingと既存Sequence Mailboxを使用し、連続Clickの古い結果は採用しない。
  ColorはPicking後もShader Read Layoutへ戻し、SwapChainのLOAD Passへ復帰する。
  Frame SlotのTarget強参照はFence後のReadback回収まで維持し、Resize / ShutdownではGPU完了後に破棄する。
- Game Viewは整数Attachment / Readbackを生成しない。Picking Fragment ShaderはMSBuildで自動生成し、
  `.vcxproj` / `.vcxproj.filters` / `structure.txt`も更新した。
- 自動検証済み: 新Shaderのglslcコンパイルとspirv-val、変更したVulkan C++のGCC C++17構文確認。
  独立GPUテストをMesa llvmpipe（LLVM 19.1.7）で実行し、背景、Depth遮蔽、TopLeft位置、最前面ID、
  2 Slot、Fence後の公開、古いClick破棄、Target再生成を確認。Khronos Validation Layerと同期検証でError 0件。
  GCCでは既存Base.hの無効コードを除いた一時ヘッダーと既存同名宣言用の`-fpermissive`を使用した。
- 未検証: Windows / MSVCの正式ビルド、実GPU Driver、Editor実データのClick選択、Resize・高DPI操作。
  GPUテストの実行手順は`Root/Tests/README.md`に記載。Phase 5 / 7の実機Exit Gateは未完了のまま維持する。
- 次の残実装: Phase 7の補助Window計測、およびDrawList外の一時Allocation計測。

### 2026-11-01 Phase 7: 残実装のWindow別計測とDrawList外Allocation計測

- 実装済み: Applicationが同じFrameで描画完了したMain/補助Windowの値Snapshotを公開し、Statisticsへ
  Window ID別表示・全Window合計・CSVのScope別集計を接続。最小化等で描画しなかったContextの古い値は再採取しない。
- Close済みWindowの履歴はセッション内で保持し、Window別履歴は64件まで。超過分も全Window合計には含め、
  省略したWindowサンプル数をPanel/CSVへ明記する。全Frame自体の履歴配列は保持しない。
- 実装済み: 明示的な計測用ビルドだけGlobal new/deleteを置換し、UI処理区間の成功したC++確保件数/bytesを計測。
  Thread-localなScopeで集計し、Aligned/Sized/Nothrow/0 byte/new_handlerと入れ子・例外時復帰を扱う。
  通常ビルドは置換せず、未計測を0として記録しない。項目別SampleCountを持ちCSVではN/Aを出力する。
- 対象区間と除外範囲、Baseline比較条件はCODEX_CLOUD.mdへ記載。DrawList外のSTL一時確保も含むが、
  malloc/GPU/OS、他Thread、別DLL独自Allocator、入力Callback、起動処理、Explicit Backendの区間外描画準備は含まない。
  確保要求累計であり、一時領域の生存量・Peak Heapとして扱わない。
- 検証: 独立CPUテストをLinuxで計測有効/無効、最適化有効、およびUBSan有効で実行。複数Window、集計、履歴上限、
  未計測値、CSV、C++確保契約を確認。既存UIテストへ同じテストとUIContextの公開値確認を登録。
  GCC構文確認には既存の無効コードを除いた一時ヘッダーと既存同名宣言用の-fpermissiveを使用する。
- Windows CIへAllocation計測モードのCPU UIテストジョブを追加。通常と計測ビルドの出力は分離する。
  Windows正式ビルド・CPUテスト全体・実機の切り離し/Close/高DPI/長時間操作・Baseline実測は未確認。
  Phase 7の実測・実機Exit Gateは継続する。

- PR #350のWindows CIで、master由来のCore/Data両JsonParser.cppが同じJsonParser.objへ出力され、
  LNK2019/LNK2001が発生していた。CoreJsonParser.obj / DataJsonParser.objへ分離し、
  通常・CPU UI・GPUテストおよび計測ビルドで衝突しないようにした。Windows再実行結果で確認する。
