# Raven RHI 統一ロードマップ・詳細実装計画（改訂版）

- 対象リポジトリ: https://github.com/kou42/Raven
- 基準ブランチ: master
- 基準コミット: [145fed5aa0a1bd27097bb336ad1a7cdcd7b57772](https://github.com/kou42/Raven/commit/145fed5aa0a1bd27097bb336ad1a7cdcd7b57772)（#622: ダムブレイクデモの水面描画追加）
- 監査・改訂日: 2026-12-27
- 状態: 設計・計画の改訂。RU00〜RU13の実装着手を承認したものではない。
- 本書の承認・実施・PR・マージは [AGENTS.md](../../AGENTS.md) のマイルストーン承認ゲートに従う。

## 1. 目的・適用範囲

Legacy / Explicit RHI に分かれている公開API、Resource生成・更新、描画命令、描画先、Frame進行を統一する。OpenGL、DirectX 12（以下DX12）、Vulkanで同じScene / Mesh / Material / UIを扱い、APIの違いをPlatform実装に閉じ込める。既存のDX12/VulkanのScene RHIを本流として活用し、OpenGLを段階的に接続する。旧OpenGL経路をDX12/Vulkanへ複製しない。

### 達成すること

- Materialの色・Alpha・Texture・Surface分類・Shader Parameterの単一の正規データを定め、Entity固有のDraw Parameterを分離する。
- CPU Asset・GeometryとDevice上のGPU Resourceを分離し、Device / Context / Frame Slot / Generationの所有と同期を明示する。
- 共通のGraphics Pipeline、Graphics Command、RenderTarget、描画QueueおよびFrame Lifecycleを利用する。
- Editor Scene/Game View、Picking、Outline、Raven UI、複数Window、Debug描画、Dynamic Meshを維持する。
- 既存RHI Compute、CPU/GPU切替、GPU Readbackを破壊せず、Graphics連携に必要なResource利用状態・Pass契約を追加する。
- 新しい水面描画等のMulti-pass処理を共通RHIへ接続するための基礎を作る。
- 旧APIは移行中だけ互換Adapterとして維持し、利用側の移行・検証後に撤去する。

### 対象外・境界

- DirectX 11の新規対応、Application実行中のBackend切替、別Native Device間での暗黙Resource転送。
- Renderer全体の作り直し、独立RuntimeWorldの導入、物理Solver自体の再実装、Dear ImGuiの再導入。
- Render Graphの本格導入、Async Compute専用Queue、全Format・MSAA・任意Shader・PBR等の無条件な完全対応。必要な最小契約をRU00/RU05/RU08/RU12で決め、拡張は別計画または再承認とする。
- Backend内部のOpenGL / D3D12 / Vulkan native API呼び出しそのものは正当な実装。GLFWのWindow/Input等も描画の二重管理とは区別する。

## 2. 実装状況と監査根拠（2026-12-27）

以下は基準コミットのソースと関連文書から確認した状態。コードが存在することと、同一HEADのビルド・GPU実機回帰成功は区別する。この改訂ではWindows Build run [52084897437](https://github.com/kou42/Raven/actions/runs/52084897437) は確認時点でin_progress、実機検証は再実施していない。後日状態が変わった場合はRU00で最新SHAと試験結果を記録する。

以降の実装パス（特記なし）は `Root/Root/Raven/` からの相対パス。既存ファイルの .h/.cpp は必要な方のみ変更する。新しい名前は設計候補であり、未作成の既存APIとして扱わない。

| 領域 | 既存資産・根拠 | 残課題・対応先 |
|---|---|---|
| Material Color | `Renderer/Material/Material.h/.cpp`: m_uniforms と m_RHITint、SetUniform / SetRHITint、SurfaceTypeの明示設定とu_Alpha推論。 | 値が同期されない。標準RGBA、Textureと独自Uniformの区別。RU02/RU07 |
| Material共有 | `Scene/SceneGame.cpp`: 共有MaterialをEntityごとに着色、`Renderer/Renderer.cpp`: QueueにMaterial Refを保持して後段で参照。 | Submit後の上書きで別Drawへ色が伝播する可能性。Draw Parameter/Snapshotを分離し回帰で確認。RU02/RU09 |
| Texture | `Renderer/Texture/Texture.h`, `Renderer/RHI/RHITexture.h`, `Assets/TextureAsset.h/.cpp`: CPU decodeとLegacy finalize / CreateRHITextureが存在。 | Format/Usageの重複、GPU Cache、UI/Font/glTF/RenderTarget原点。RU01/RU03 |
| Mesh | `Renderer/Mesh/Mesh.h/.cpp`: BuildLegacyResources / BuildRHIResources、SyncGeometry / SyncRHIResources、2種類のResource・Revision。共通CPU頂点展開は存在。 | Device単位の同期、更新失敗、固定トポロジー制約、VAO互換。RU04 |
| Pipeline | `Renderer/RHI/RHIDevice.h` にCreateGraphicsPipeline / GetGraphicsPipelineTargetあり。 `Renderer/RHI/RHIGraphicsPipelineSpecification.h` はSPIR-V/DXILを検証しOpenGLを拒否。 | OpenGL実装、Shader契約、Pipeline Cache。RU05 |
| Command | `Renderer/RHI/RHICommandList.h` はLegacy Pipeline/Texture/VertexArray・void・左下Scissor。 `Renderer/RHI/RHISceneFrameLifecycle.h` のRHISceneCommandListはRHI型・bool・左上Scissor。 | Explicit側を本流にOpenGL Adapter。命令・結果・Pass・座標規則。RU06 |
| Material Snapshot | `Renderer/RHI/RHIMaterialProperties.h` はTint / Texture / SurfaceTypeのみ。`Renderer/RHI/RHISceneMeshRenderer.h` がMaskedを拒否。 | BaseColor、AlphaCutoff、複数Binding、Unlit/Lit、Unsupported診断。RU07 |
| Offscreen / Editor | `Platform/DirectX12/DX12SceneRuntime.cpp`, `Platform/Vulkan/VulkanSceneRuntime.cpp`, `Renderer/RHI/RHIOffscreenRenderTarget.h`, `Editor/EditorLayer.cpp`: Explicit Offscreen、非同期Picking、Outlineあり。 | OpenGL Framebufferとの共通契約。RenderTarget互換、非同期Readback、Resize。RU08 |
| Scene Queue | `Renderer/Renderer.cpp`: 共通受付とOpenGL即時Flush、Explicit Prepare。透明DepthはAABB最奥点。 `Renderer/RHI/RHISceneDrawItemBuilder.cpp` はLocal Bounds中心、RHISceneMeshRendererは別ソート。 | 同一Snapshot・ソート・統計・Draw/Pass/Queueの統一。RU09（2026-12-28に実装。現状は5章のRU09記録を参照） |
| UI / Debug | `UI/Rendering/UIGeometryBuilder.h` を双方のUI Backendで利用。3 Backendとも `ExplicitUIRenderer` とRendererのDebug Line Queueで描く。 | 実機での表示、異DPIのMonitor移動、IMEの確認。RU10 |
| Frame / 複数Window | `Core/Application.cpp`, `Renderer/RHI/ISceneRuntime.h`, `Renderer/RHI/RHISceneFrameLifecycle.h`: 3 Backendとも `ISceneRuntime` でFrameと補助Windowを進める。 | 実機でのResize・最小化・終了の確認。RU11 |
| Compute | `Renderer/RHI/RHICompute.h`, `RHIExplicitComputeFrame.h`, 各BackendのCompute実装、`Renderer/Compute/`。 | RHI Computeを再実装せずGraphicsとの利用状態、Completion、Capabilityを守る。RU01/RU12 |
| 水面描画 | `Physics/Fluid/Debug/FluidSurfaceRenderer.cpp`: R32F深度、R16F厚み、平滑化、合成、native GL状態退避・GPU時間。 `DamBreakScene.cpp` はExplicit時に水面生成を行わない。 | Format、Sampling/Attachment兼用、複数Texture、非Indexed Draw、Pass、Barrier、Timestamp。RU12 |
| Dear ImGui | [UI M7記録](../../docs/UI_MODERNIZATION_M7_VIEWPORT.md) および [撤去記録](../ui/RAVEN_IMGUI_PHASE7_VALIDATION.md) に製品から撤去済みと記載。 | 再対応不要。Raven UIの機能維持が対象。RU10/RU13 |

### Backend別の共通契約（実装存在の判定）

| 契約 | OpenGL | DX12 | Vulkan |
|---|---|---|---|
| RHIDevice::CreateBuffer / CreateTexture | 有 | 有 | 有 |
| CreateGraphicsPipeline / GetGraphicsPipelineTarget | 共通Scene RHI未対応 | 有 | 有 |
| RHISceneCommandList | 未対応（旧RHICommandListあり） | 有 | 有 |
| RHIOffscreenRenderTarget | 未対応（Framebufferあり） | 有 | 有 |
| Scene Frame Lifecycle | 有（OpenGL Adapter） | 有 | 有 |
| Raven UI / Debug | 旧経路あり | Explicit経路あり | Explicit経路あり |
| 補助Window | 有 | 有 | 有 |
| Compute Encoder | 有（Capability条件あり） | 有（Capability条件あり） | 有（Capability条件あり） |

上の表は監査時点の記録である。最新の対応は5章のRU13記録を参照する。「有」は実装入口の存在のみを意味し、全Format・GPU・実機・組み合わせの対応を意味しない。Dear ImGui、旧RendererAPIなど過去に解消済みの項目を再実装しない。

### 過去計画との関係・旧Phase対応表

| 旧Phase | 新RU | 状態・移行方針 |
|---|---|---|
| 0 Legacy境界監査 | RU00/RU01 | 最新HEADで再監査 |
| 1 Material Color | RU02 | 単一RGBAに加えDraw Parameterを分離 |
| 2 Texture | RU01/RU03 | CPU decode資産を活用 |
| 3 Buffer / Mesh | RU04 | 二重Revision、アップロード契約を整理 |
| 4 Material Properties | RU02/RU07 | Masked/Lit、Parameter Layoutを扱う |
| 5 Shader / Pipeline | RU05 | OpenGL共通Graphics Pipelineを基盤化 |
| 6 CommandList | RU06 | RHISceneCommandList側へ収束 |
| 7 RenderTarget | RU08 | Explicit既存機能を再利用 |
| 8 Renderer | RU09 | Queueと透明ソートの共通化 |
| 9 UI / Debug | RU10 | 共通Geometryと既存UI回帰を維持 |
| 10 Frame Lifecycle | RU01/RU11 | 所有・同期設計は先行、Application統合は後段 |
| 11 Legacy削除 | RU13 | 全利用元移行後に互換層撤去 |
| 新規 | RU12 | Compute連携、複数Passと水面描画 |

旧版はGit履歴（基準コミットの[旧ロードマップ](https://github.com/kou42/Raven/blob/145fed5aa0a1bd27097bb336ad1a7cdcd7b57772/roadmap/proceed/RAVEN_RHI_UNIFICATION_ROADMAP.md)）に残す。関連文書の完了記録を上書きしない。

| 文書 | 役割 |
|---|---|
| [RHI_MAINLINE_ROADMAP.md](RHI_MAINLINE_ROADMAP.md) | 通常Applicationへの本流統合方針・履歴（DX12/VulkanにLegacy CommandListを新設しない） |
| [RHI_MIGRATION_CHECKLIST.md](RHI_MIGRATION_CHECKLIST.md) | Legacy移行・OpenGL互換State等の過去チェックリスト |
| [RHI_COMPUTE_SDF_ROADMAP.md](RHI_COMPUTE_SDF_ROADMAP.md) | Compute / SDF / Fieldの実装と実機検証記録。既存演算の再計画は行わない |
| [RAVEN_UI_ROADMAP.md](../ui/RAVEN_UI_ROADMAP.md) | Raven UI機能・Widget・入力等 |
| [phase7-backend-comparison.md](../../docs/phase7-backend-comparison.md) | 固定Scene比較、補助Window、30分操作・性能測定の検証方法 |
| [Explicit Frameテスト](../../Root/Root/Raven/Core/Tests/README.md) | Frame結果のCPU Mock回帰、Shutdown/終端状態 |

## 3. 目標アーキテクチャと責務

```text
Scene / ECS / Editor / Physics / Animation / UI
    | CPU Asset / MeshGeometry / Material / Draw Parameters
    v
Renderer: Submit -> Snapshot -> Prepare Resources -> Pass/Queue
    |                          | Pipeline Cache / Target
    v                          v
RHIDevice / GPU Resource / Graphics Command / Compute Encoder
    |  Frame Lifecycle / Completion / Resource usage & ownership
    +------------------+------------------+
    v                  v                  v
Platform/OpenGL   Platform/DirectX12   Platform/Vulkan
```

- Materialは共有材質、Draw ItemはEntity固有パラメータ（Transform、Tint override、ID、Sort key）を持つ。GPU BindingはRenderer/Commandが担当する。Materialが命令を即時発行するのは移行用に限定。
- CPU AssetはDeviceに依存しない。GPU Resourceは共有可能なNative Device識別・Generationと場合によりContext/Window固有情報を持つ（例: OpenGL VAO、Vulkan RenderPass互換）。RHIのC++ラッパーアドレスだけで共有可否を判定しない。
- 同一GPU Resourceとは同一Native Device共有領域に属するリソースを指す。別Deviceへの利用は再生成または明示エラー。DescriptorやVAO等は別の適用範囲を持つ。
- RendererはDraw ItemをSubmit時点の値として確定する。高頻度データの深いコピーは避け、変更不可の値/Revision/参照寿命を明示。PrepareでGPU準備を終え、Frame内では確定済みSnapshotを記録する。
- GraphicsとComputeの命令は別のEncoderを維持し、Resource利用状態・Frame完了との接続を共有する。ComputeをGraphicsの派生APIへ無理に混在させない。
- 共通論理Scissor/Viewportは左上原点の実Pixelとする（OpenGL旧契約はAdapterで変換、負値・Clip交差・DPIの互換性を維持）。画像UVの原点はTexture/Viewの内容生成規則で管理し、Backend名のみで反転しない。行列積順とClip space変換は既存Raven Math/Builderの規約を維持し、二重補正を避ける。
- Surfaceは明示分類（Opaque / Masked / Transparent）、Depth/BlendとAlpha合成方式を契約化。透明ソートはView空間の共通規則（初期案: Local AABB 8点の最奥Depth、安定ソート、Bounds欠落時Entity原点）。交差する透明面の完全解決は対象外。
- FrameはWindow単位で Prepare -> Begin/Acquire -> Record -> End/Submit -> Present。成功FrameのSubmit/Presentは同じWindowについて各1回。GPU完了はPresentそのものでは判定しない。失敗・Resize時の準備済みSnapshot破棄、終端Fatal状態を維持。
- 未対応機能の暗黙無視・別Backendへの自動変更を禁止。Capability/失敗内容を診断し、明示仕様でのみfallback（例: 白Texture、Particle描画）を選ぶ。

## 4. 実施順序・ステータス・承認

| ID | マイルストーン | 優先 | 主な先行条件 | 状態 |
|---|---|---|---|---|
| RU00 | 現状監査・検証基準確定 | P0 | なし | 実装済み・検証待ち |
| RU01 | Device / Resource / Lifetime契約 | P0 | RU00 | 実装済み・検証待ち |
| RU02 | Material Color / Draw Item | P0 | RU00, RU01 | 実装済み・検証待ち |
| RU03 | Texture / Texture Asset | P1 | RU01, RU02 | 実装済み・検証待ち |
| RU04 | Buffer / Mesh / Revision | P1 | RU01 | 実装済み・検証待ち |
| RU05 | Shader / Graphics Pipeline | P1 | RU01, RU03, RU04 | 実装済み・検証待ち |
| RU06 | Graphics CommandList | P1 | RU05 | 実装済み・検証待ち |
| RU07 | Material Snapshot / Shader Binding | P1 | RU02, RU03, RU05, RU06 | 実装済み・検証待ち |
| RU08 | RenderTarget / Render Pass | P1 | RU01, RU03, RU06 | 実装済み・検証待ち |
| RU09 | Scene Renderer / Queue | P1 | RU04, RU06, RU07, RU08 | 実装済み・検証待ち |
| RU10 | UI / Debug描画 | P2 | RU08, RU09 | 実装済み・検証待ち |
| RU11 | Application / Frame Lifecycle | P1 | RU01, RU08, RU09, RU10 | 実装済み・検証待ち |
| RU12 | Compute連携 / Multi-pass Rendering | P2 | RU01, RU06, RU08, RU11 | 実装済み・検証待ち |
| RU13 | Legacy撤去 / 最終検証 | P2 | RU00〜RU12 | 実装済み・検証待ち |

原則 RU00 → RU01 → RU02 → RU03 → RU04 → RU05 → RU06 → RU07 → RU08 → RU09 → RU10 → RU11 → RU12 → RU13 の順に、承認された1つのRUのみ作業する。RU03/RU04のResource契約に不足する最小Device APIやRU05のTarget情報は承認範囲内で仮Adapterまたは共通仕様を用意する。RU01で同期・Frame契約を設計して循環参照を避け、Runtime一本化はRU11まで遅らせる。RU06時点の最小Default Passは既存Frame上で成立させ、汎用OffscreenはRU08で接続する。依存先の仕様・実装変更が承認範囲を超える場合は停止し再承認を求める。

各RUは (A) 設計確定、(B) 最小実装とテスト、(C) 利用側移行と検証 の順で行う。複数PRが必要な場合も当該RUの目的と範囲を守り、別RUへ無断で進まない。ステータスは未着手 / 実装中 / 実装済み・検証待ち / 完了 / Blocked を用いる。

### PR・品質ゲート（全RU共通）

1. 最新master SHA、関連ファイルと全呼び出し元、変更範囲、依存先、リスク、実行予定テストを提示して承認を得る。
2. 作業ブランチから小さい論理差分を作成。新規ソース・移動を含む場合はstructure.txt、vcxproj.filters、必要なビルド設定の整合を確認。AGENTS.mdの命名、コメント、1行1処理、h/cpp・h/inl方針を守る。
3. CPU SelfTest、該当GPU/実機チェック、Debug/Release x64、差分確認を実施。既存テストだけで保証できない場合は具体的な回帰を追加。未実施項目は理由と再実行手順を記す。
4. 失敗時は元の正常経路を維持する。テストを削る、無条件に成功扱いする、暗黙fallbackを追加することで完了させない。
5. PRへ目的、対象、テスト結果（実行コマンド・環境・exit code・ログ・SHA）、未実施、次の課題を記録。マージは個別承認。必要な実機未検証が残る場合は「検証待ち」またはBlockedにする。

## 5. マイルストーン別詳細実装指示

### RU00 — 現状監査・検証基準確定

**目的・依存:** RU00は実装変更前の基準を確定する。先行RUなし。重大なビルド不具合がある場合は新機能より先に修復計画を提示して承認を得る。

**対象:** 本書、`structure.txt`, `AGENTS.md`, `Root/Root/main.cpp`, `Root/Root.sln`, `.github/workflows/windows-build.yml`, `scripts/build-windows.ps1`, `scripts/bootstrap-windows-build.ps1`, 関連ロードマップ、Renderer/RHI・Platform・Asset・Editor・UI・Physics・Animationの全到達経路。今回は監査・記録のみを想定。

**実装指示**

- [x] RU00-01: master SHA、対象ブランチとの差分、既存のRHI関連PR・テストを収集。構造の正本と実ファイルを照合。
- [x] RU00-02: `SetRHITint`, `SetRHITexture`, `GetRHIProperties`, `HasLegacyPipeline`, `IsExplicitSceneMode`, `LegacyMeshResourceCreation`, `BuildLegacyResources`, `SyncRHIResources`, `GetLegacyTexture`, `SetRHIRenderTargetTexture`, `RenderCommand`, 各Factory、およびPlatform外のnative API利用を検索。宣言・テスト・実行到達箇所・意図的な境界・移行RUに分類する。単に検索hitを全削除対象としない。
- [x] RU00-03: 各Backend/DeviceでBuffer/Texture/Format・Mip/Sampler/Shader/Pipeline/Draw/Target/Picking/Depth/Blend/Compute/Windowの対応表を作る。実装存在、GPU実機確認済み、未対応、未確認を区別。
- [x] RU00-04: 所有関係図とData Flow（Asset Import→Resource→Draw Snapshot、Application→Frame→GPU完了→Release、Main/Auxiliary）を1件ずつ追跡。ComputeのCompletionと既存Diagnosticsも確認。
- [ ] RU00-05: Windows Debug/Releaseビルド、CPU SelfTest、3 Backend通常起動/固定Comparison Sceneの再現手順、描画・性能・Validation基準を取得。暫定または過去のCSVは別扱い。使用したGPU/Driver/SDK/Toolset、DPI、Resolution、実行SHA、未実施の理由を保持。
- [x] RU00-06: 次RUの変更ファイル・具体的なAPI互換方針・先行依存・テストを確定。必要な関連文書修正は別範囲として提示。

**検証:** 共通ビルドB1/B2、CPU C1〜C3、実機 G1/G2/G5/G7（§6）。全個別機能の試験実施可否を一覧にする。

**完了条件:** 監査台帳が作成され、すべての主要残存境界がRUに対応し、同一HEADのビルド・3 Backend実機Baselineの結果/未確認範囲が明示される。基準未取得または致命的な回帰は検証待ち/Blockedとし、実装前に判断する。

**注意:** 旧計画やNotionの過去状況は現行実装の証拠にしない。既存実機検証の記録を破棄しない。

#### RU00 監査台帳

**基準・構造（RU00-01）**

- 基準は [master 5f99506d](https://github.com/kou42/Raven/commit/5f99506d912814b1972b8bab031633b0fc145673)。着手時の `work` と同一で差分0。監査ブランチはこのSHAから作成。
- 関連PRは DX12補助Window [#353](https://github.com/kou42/Raven/pull/353)、Vulkan補助Window [#354](https://github.com/kou42/Raven/pull/354)、固定比較Scene [#355](https://github.com/kou42/Raven/pull/355)、Explicit Outline [#364](https://github.com/kou42/Raven/pull/364)、Compute基盤 [#388](https://github.com/kou42/Raven/pull/388)〜[#397](https://github.com/kou42/Raven/pull/397)、GPU水面 [#622](https://github.com/kou42/Raven/pull/622)。テスト入口と現行結果は下表に記録。
- `structure.txt` のWindowsツリーを階層ごとに展開し、`Root/Root/Raven` の実ファイルおよびGit追跡件数と照合。181ディレクトリは一致。双方1865ファイルのうち1848パスが一致し、Math直下の17ファイルが台帳上では `Math/Control/` に含まれる（例 `MathClosestPoint.h`、`MathCurve.h`、`MathGeometry.inl`）。今回は差異を記録し、正本更新は別範囲とする。

**残存境界（RU00-02）**

パスは `Root/Root/Raven/` 基準。宣言・コメント、テスト、および実行経路は区別する。

| 検索対象 | 所在・実行上の役割 | 移行先 |
|---|---|---|
| `SetRHITint` / `SetRHITexture` / `GetRHIProperties` | 宣言とアクセサは `Renderer/Material/Material.h`。Tintの設定元は `Scene/Debug/EditorBackendComparisonScene.cpp` と `Scene/ExplicitCubeSceneDemo.h`。Texture setterは基準の製品コードに呼び出しなし。読み出しは `Renderer/Renderer.cpp` のSnapshotと `Platform/Vulkan/VulkanSceneTriangleDemo.cpp` のデモ経路。 RU13で `SetRHITint` と `SetRHITexture` を削除した。 | RU02/RU03/RU07 |
| `HasLegacyPipeline` / `IsExplicitSceneMode` | 前者はMaterial宣言、RendererのLegacy描画判定、比較Scene・ExplicitCubeの生成、`Core/Tests/ExplicitSceneFrameSelfTests.cpp` の回帰。後者はRendererのモード判定を `SceneGame`、`SceneTitle`、比較Scene、`DestructionWallScene`、`DebugTextOverlay`、`PhysicsDebugRenderer` が参照。RU09後にSceneで残っていたSceneGameのSDF Compute記録とDam Breakの水面生成の参照は、RU12でなくした。Debug描画の3クラスは、RU10で参照をなくした。 RU13で両方を削除した。 | RU05/RU09/RU10/RU11 |
| `LegacyMeshResourceCreation` / `BuildLegacyResources` / `SyncRHIResources` | Mesh内部でLegacy Resourceの構築を選択。PrimitiveMeshFactory、SceneGame、比較Scene、ExplicitCube、DestructionWallが生成条件を渡す。Explicit側では `Scene/Scene.cpp` とRendererがMesh Revisionを同期。Explicit FrameとDam Breakにテスト参照あり。RU09後、Sceneは生成条件を渡さない。残るのは比較Scene・ExplicitCubeの引数と、描画Resourceを作らないSelf Testの指定。 RU13で `SyncRHIResources` 以外を削除した。 | RU04/RU09/RU12 |
| `GetLegacyTexture` / `SetRHIRenderTargetTexture` | UITextureView、UIGeometryBuilder、UITessellatorでLegacy Textureを扱う。RU10後、描画時は `UITextureView::ResolveRHITexture` だけでRHI Textureへ解決する。EditorViewportRavenPanelはUIImageへExplicit ViewportのRHI Textureを渡す。UIからView参照を失効させる境界も追跡対象。 RU13で `GetTexture` へ改名した。 | RU03/RU08/RU10 |
| `RenderCommand` | OpenGL Device/CommandListの入口。Application/WindowManager、Renderer、Mesh/Material/Texture、OpenGLUIRenderer、Sandbox、SceneGame・比較Scene、Physics DebugとAstro/EM/Fluid/SoftBody/Thermalデモが使用。Platform内のOpenGL Buffer/Texture adapterはnative実装境界。 RU13後の役割は、OpenGLのDeviceと描画先の保持だけである。 | RU01/RU04/RU05/RU06/RU09/RU10/RU11/RU12/RU13 |
| Factory | RU11後、`RHISceneRuntimeFactory` が3 BackendのRuntimeを作成し、未対応のBackendではnullを返す。OpenGLのDevice/CommandListは `RenderCommand` が1つだけ保持し、`OpenGLSceneRuntime` が生成と解放の時点を決める。PrimitiveMeshFactoryとLitMaterialFactoryは生成callerの互換対象。PlatformのDX12FactoryおよびVulkan Device/SwapChain生成はnative所有境界。 | RU01/RU04/RU05/RU07/RU11 |
| Platform外のnative利用 | FluidSPHDemoLayer・RunGPUGridFluidDemoのデモ境界、`Core/Application.cpp` のGLFW Clipboard/入力/時刻/Window操作、`Renderer/RHI/ClearBackendDemo.cpp` とExplicitCubeのGLFWデモ。GLFWキー定数だけの参照、コメント、Mock変数も検索で当たる。 | 水面はRU12で共通RHIへ移行済み。FluidSPHDemoLayerとRunGPUGridFluidDemoはOpenGL専用のまま残る。WindowはRU11、Debug/UIはRU10。専用Smoke入口はRU13で残存要否を判定 |

**Backend / Device（RU00-03）**

ここでの「あり」は基準SHAのソースで実装を確認した項目。全行とも同一SHAのGPU結果は未確認。過去の実機確認範囲は [Phase 7記録](../../docs/phase7-backend-comparison.md) にある。

| 契約 | OpenGL（`OpenGLRHIDevice`） | DX12（`DX12SceneRHIDevice`） | Vulkan（`VulkanSceneRHIDevice`） |
|---|---|---|---|
| Buffer | RHI BufferとLegacy VAO/Buffer | Scene RHI Buffer、Frame保持 | Scene RHI Buffer、Context保持 |
| Texture / Format / Mip | RHI TextureにR8/RGB8/RGBA8/R32I/D24S8の変換。水面R16F/R32Fは専用native GL | Scene Texture生成はRGBA8、1 mip。Targetは別経路 | Scene Texture生成はRGBA8、1 mip。Targetは別経路 |
| Sampler | GL Texture設定。共通Sampler仕様は未確定 | Pipeline側のSampler設定。共通Sampler仕様は未確定 | Scene TextureのVkSampler。共通Sampler仕様は未確定 |
| Shader / Pipeline | Legacy GLSL/Pipeline。Scene RHI Graphics Pipeline未対応 | DXIL、Scene Graphics Pipeline | SPIR-V、Scene Graphics Pipeline |
| Draw | Legacy CommandList/Indexed Draw。Scene CommandList未対応 | Scene CommandList/Indexed Draw | Scene CommandList/Indexed Draw |
| Target / Picking | Legacy Framebufferの整数Picking Attachment | Explicit Offscreen Targetと非同期Readback | Explicit Offscreen Targetと非同期Readback |
| Depth / Blend | Legacy Pipelineと比較Scene用Profile | Scene Graphics Pipelineと比較Scene用Profile | Scene Graphics Pipelineと比較Scene用Profile |
| Compute | RHI ComputeはCapability条件付き。Graphics初期化はGL 3.3も対象 | RHI Compute Encoder、Queue/Fence連携 | RHI Compute Encoder、Queue/Frame Sync連携 |
| Main / 補助Window | OpenGL Frame LifecycleとWindowManager。共有ContextとContext固有状態を区別 | Runtime所有のMain/補助Contextと共有Device/Queue | Runtime所有のMain/補助Contextと共有native Device。SwapChain/Descriptor互換は別判定 |

Depth/Blendの実装は個別の描画経路に存在する。Explicit SceneのMasked Materialは現行Snapshotが拒否し、すべてのFormat/Pass/Shader組み合わせをサポートする根拠はない。

**所有関係・Data Flow（RU00-04）**

```text
Asset Import → TextureAsset（CPU Pixel）
  ├→ FinalizeRuntimeTexture → Legacy Texture → OpenGL UI
  └→ ExplicitUIRenderer → CreateRHITexture(Device) → RHI Texture → UI描画

Primitive / glTF Geometry → Mesh（CPU Geometry / Revision）
  → Scene Entity・Renderer Queue（Mesh/Material Ref）
  → SyncRHIResources → BuildRHISceneMeshSnapshot（Buffer / Tint / Texture Ref）
  → Scene CommandList → ContextのGPU参照保持 → GPU完了後に解放

Application → Main Window + Main Lifecycle（GL）または Explicit Runtime（DX12/Vulkan）
  → Main Begin / 描画 / End / Present → 補助Window描画
  → Context / Frame SlotのGPU完了 → 保持ResourceとWindowの解放
```

- `Assets/TextureAssetImporter.cpp` と `Assets/TextureAsset.cpp` はdecode結果をCPU側に保持。基準SHAで `CreateRHITexture` を呼ぶ製品コードは `UI/Rendering/ExplicitUIRenderer.cpp`。Scene MaterialのSnapshotは `GetRHIProperties` のTextureまたは白fallbackを使用するため、AssetのdecodeだけではSceneへのRHI Texture接続は成立しない。
- `Renderer/Renderer.cpp` はMesh同期と空Indexを確認してからSnapshotを構築。Queueが保持する共有MaterialはSnapshot構築まで参照されるため、同一Materialに別Entityの設定を上書きする場合はRU02でSubmit単位の値保持を扱う。
- `Core/Application.cpp` はOpenGL MainのEnd/Presentを所有し、ExplicitのMain End/PresentはRuntimeへ委譲。Explicit補助UIはMain後に同一Queueへ投入。DX12 ContextはFrameにBuffer/Pipeline/Texture/Targetを保持してFence完了後に解放。Vulkan ContextはFrame Sync、Draw Buffer保持、SwapChain再生成・Shutdown時のWaitIdleを持つ。OpenGL側はWindow/Context生存と共有範囲を確認する必要があり、Presentだけから共通GPU完了を推定できない。
- `RHIExplicitComputeFrame::Retain` はResourceを保持し、`TrackCompletion` はcallbackから成功/失敗を受け取る。DX12/Vulkan ContextはSubmit後のGPU完了確認結果を通知する。CPU参照の寿命とGPU完了は別契約。観測点はRendererのSnapshot拒否ログ、ApplicationのRHI TraceScope、比較SceneのManifest、BackendのValidation、保留Readbackの結果。

**検証エビデンスと追試（RU00-05）**

| ID | 基準SHAの結果 | 追試・観測 |
|---|---|---|
| B1/B2 | [Windows Build #738](https://github.com/kou42/Raven/actions/runs/52087588671) のDebug x64、Release x64ともsuccess。各Bootstrap、Build、ログArtifact stepもsuccess | Windows 2022、Vulkan SDK 1.4.363.0（bootstrap指定）。`./scripts/build-windows.ps1 -Configuration Debug -Platform x64 -SkipBootstrap` とRelease版。コンパイラ実版と警告件数は未採取 |
| C1 | 未実行。mainに入口あり | Debug Root.exe `--test-explicit-frame` |
| C2 | 未実行。mainに全入口あり | Debug Root.exeで `--test-scene-runtime`、`--test-scene-view`、`--test-scene-transforms`、`--test-scene-lifecycle` を個別実行 |
| C3 | 未実行。mainに全入口あり | Debug Root.exeで `--test-editor-viewport`、`--test-editor-entity-commands`、`--test-editor-scene-lifetime` を個別実行 |
| C4/C5 | 個別入口を確認。未実行 | `RavenUITest=true` の `RavenUITests.exe` と§6の各Root.exe入口。UI GPU統合は `RavenUIGPUTest=true`。引数と必要環境は [テストREADME](../../Root/Tests/README.md) |
| G1/G2 | 3 Backendとも未実行 | `Root/Root` を作業ディレクトリにし、同じRelease x64 Root.exeで `--backend=opengl` / `--backend=dx12` / `--backend=vulkan` を個別起動。通常起動を検証後、各引数に `--editor-backend-comparison` を追加 |
| G3/G4/G6 | 個別実機は未実行 | §6のMaterial/Mesh、UI/Debug、GPU Compute入口で分けて検証。手動GPU workflowのOpenGL統合のみでは3 Backendの比較をカバーできない |
| G5/G7 | 3 Backendとも未実行 | Scene/Game表示、選択・非選択、Picking/Outline、Resize/minimize/restore、Dock分離・異DPI・Close復帰、終了時Validation。一部の補助WindowはGPUテストの `--dx12-auxiliary` / `--vulkan-auxiliary` で先に確認可 |
| G8 | 未計測 | 同一Release、固定Scene、DPI/解像度/パネル/選択状態を揃え、Warmup後のFrame時間・Draw/Index/Upload/メモリ、利用可能なGPU時間、30分操作を測定。過去CSVは参考記録のまま保持 |

CPU SelfTestと実機の未実施理由は、ローカルがLinuxでWindows MSBuildおよび3 BackendのWindows実機環境がないため。GPUモデル、Driver、DPI、解像度、GPU実行SHAは未採取。追試では§6の記録テンプレートへ実行コマンド、SHA、終了コード、GPU/Driver/SDK/Toolset、DPI/解像度、画像・ログを記録する。G2は `static-cubes-v1` の5 Entity/4 Mesh、Camera、Geometry、Tint、色とDepth、選択前後のOutline/Gizmoを照合する。透明合成は固定Opaque Sceneとは別にG3で判定する。許容差は観測対象と測定条件を決めて記録し、画像・readback・Validationが揃うまで合格判定を保留する。

**RU01への引き継ぎ（RU00-06）**

- 共通契約は `Renderer/RHI/RHIDevice.h`、`RHIResource.*`、`RHITypes.h`、`RHIBuffer.h`、`RHITexture.h`、`RHICompute.h`、`RHIExplicitComputeFrame.*`、`RHISceneFrameLifecycle.h`、`IExplicitSceneRuntime.h`。Backend側はRU01対象のOpenGL Device/Context、DX12 Device/Context/Runtime/Fence、Vulkan Device/Context/Runtime/FrameSync。Applicationは生成・破棄境界、`ExplicitSceneFrameSelfTests.*` はMock回帰の対象。
- 既存 `CreateBuffer` / `CreateTexture` 等の署名とnull/falseの失敗契約を維持し、名前付きIdentity（native sharing domain、Context、Generation）を追加する方針。同一native Deviceの異なるラッパーは許容し、Context固有Resourceは同じsharing domainでも互換と判定しない。失効Generation、異Device、Shutdown中はnative処理前に拒否する。Frame保持とCompute Completionは既存Backendの機構を再利用し、再生成失敗時は有効Resourceを維持するかBackendの終端状態を返す。
- 先行RUなし。RU00の同一SHA実機Baselineが検証待ち。RU01ではB1/B2、C1の同一domain別ラッパー・異Device・再生成・保留破棄・失敗Completion、G5/G7、ComputeのC5/G6回帰を確認する。Structure台帳と既存比較資料の更新が必要な場合は別範囲として扱う。

### RU01 — Device / Resource / Lifetime契約

**目的・依存:** RU00の結果から共通のDevice識別・生成世代・GPU完了とCPU参照の契約を確定し、以降のResource/Cacheの土台にする。アプリケーション統合はRU11。

**主な対象ファイル:**
- `Renderer/RHI/RHIDevice.h`, `RHIResource.h/.cpp`, `RHITypes.h`, `RHIBuffer.h`, `RHITexture.h`, `RHICompute.h`, `RHIExplicitComputeFrame.h/.cpp`, `RHISceneFrameLifecycle.h`, `IExplicitSceneRuntime.h`
- `Platform/OpenGL/RHI/OpenGLRHIDevice.*`, `Platform/OpenGL/OpenGLContext.*`
- `Platform/DirectX12/DX12SceneRHIDevice.h`, `DX12SceneContext.*`, `DX12SceneRuntime.*`, `DX12Fence.*`
- `Platform/Vulkan/VulkanSceneRHIDevice.*`, `VulkanSceneContext.*`, `VulkanSceneRuntime.*`, `VulkanFrameSync.*`
- `Core/Application.*`, `Core/Tests/ExplicitSceneFrameSelfTests.*`（必要な最小範囲）

**実装指示**

- [x] RU01-01: Device / native sharing domain / Context identity / Generationを区別する名前付き識別型を設計。Backendだけ・raw pointerアドレスだけで所有を判断しない。デバイス再初期化時のGeneration更新と無効化を定義。
- [x] RU01-02: Buffer / Texture / Pipeline / Target / Compute Resourceの所有・借用・共有関係、作成スレッド・記録スレッド・破棄位置を定義。共有ContextでもVAO等はContext固有、Vulkan補助WindowのRenderPass/Descriptor等は互換性を別判定。同一Native Deviceの別ラッパーを誤拒否しない。
- [x] RU01-03: Resource利用チェックを共通化。別Native Device、古いGeneration、Shutdown中、未初期化、未対応Capabilityはnative操作前に診断・拒否。既存bool/nullable APIを活用し、必要な範囲だけエラー分類を拡張。
- [x] RU01-04: Frame Slot/CompletionにGPU参照を保持し、Fence/完了後に解放する最小契約を定義。既存Contextの保持リスト、`RHIExplicitComputeFrame::Retain/OnCompletion`等の再利用を検討し、同じ保留キューを重複新設しない。OpenGLはcontext生存・共有と命令実行/同期を考慮。
- [x] RU01-05: Resource resize/recreateは新Resourceの構築成功後に参照を交換。旧ResourceのGPU使用中は保持。失敗時は従来の有効Resourceを維持するか、そのBackendの終端状態に従って明示停止。
- [x] RU01-06: Resourceの読み書き・Graphics/Compute間の可視性とCompletionの意味を定義。CPU参照が残ることはGPU完了を意味しない。Fatal/Device Lostで完了が保証できない場合はReadyを返さない。

**検証:** B1/B2、C1。Mockで同一native sharing domainの異なるラッパー、異Device、Generation更新、破棄保留・成功/失敗Completionを検証。G5/G7でResize、複数Windowの順不同Close、Shutdown、Validationを確認。既存Compute C5/G6回帰。

**完了条件:** Resourceの互換範囲と破棄条件が文書・API・テストで一致し、再生成や補助Windowを含め古いResourceが誤使用されない。GPU参照完了・未完了の区別が維持される。

**注意:** GPUの待機を毎Draw/Uploadに増やさない。既存DX12/Vulkan同期を別方式へ一括置換しない。OpenGL 3.3 GraphicsをCompute Capabilityのために4.3必須へ変更しない。

#### RU01 実装契約・検証記録

- `RHIContextIdentity` はnative共有範囲とContext世代を別々の弱参照で照合する。共有範囲のTokenはnative DeviceまたはOpenGL share groupの寿命に対応し、再初期化は新しいTokenを発行する。Context依存のResourceは生成Contextの生存も要求し、Context固有なら使用Contextの一致も要求する。Token自体はnative handleを延命しない。
- OpenGLは現在のContextでBuffer/Textureを使用し、共有Resourceの破棄時のみ同じshare groupの生存Contextを一時選択できる。Queryは生成Contextに限定する。生成・更新・記録・破棄は従来同様Window/Render Threadで行う。外部GLFW ContextのStandaloneテストや直接生成のSmoke/Mock Resourceは既存のnative検証を使う。
- DX12はMainと補助WindowでDevice/Queue共有を維持する。Picking Slot付きTargetは生成Contextに属し、Color Textureは共有範囲で使用できる。VulkanはContextの終了時に無効化されるTextureの共有と、RenderPass/Pipeline/TargetのContext固有の互換を区別する。Vulkan Bufferは生成ContextのFrame Slotで更新同期するため、別ContextのDrawは拒否する。
- Explicitは既存のFrame保持・FenceとCompute Completionを使う。完了通知はSubmitとGPU完了の両方を確認した結果を返し、失敗時の保持参照はContextの後始末まで維持する。OpenGLは既存の同期・Barrierを利用し、ResizeでGLエラーが発生した場合はBuffer仕様を更新しない。VulkanのBuffer更新は新規確保後に交換し、SwapChain再生成が部分失敗したContextは終端状態を返す。
- CPU回帰は `--test-explicit-frame` に追加。Linux上で新設の寿命・Completion検証を単独抽出して実行し、成功を確認した。WindowsのRoot.exe全体でのC1、C5と、G5/G6/G7の実機は追試対象。RU00の同一SHA実機ベースラインも引き続き検証待ち。

### RU02 — Material Color / Draw Item

**目的・依存:** RU00/RU01。RGBAの正規状態とEntity別Draw Parameterを分離する。標準色以外のTexture/Shader拡張はRU03/RU07。

**主な対象ファイル:**
- `Renderer/Material/Material.h/.cpp`, `LitMaterialFactory.h/.cpp`, `Renderer/RHI/RHIMaterialProperties.h`, `Renderer/Renderer.h/.cpp`, `RHISceneDrawItemBuilder.h/.cpp`, `RHISceneMeshRenderer.h`
- `Scene/SceneGame.cpp`, `Scene/Debug/EditorBackendComparisonScene.cpp`, `Scene/ExplicitCubeSceneDemo.h`, `Physics/Fluid/Debug/DamBreakScene.cpp`, `Gltf/GltfLitMaterialBridge.cpp`
- `Core/Tests/ExplicitSceneFrameSelfTests.cpp`、RU00で特定したMaterial caller（移行対象のみ）

**実装指示**

- [x] RU02-01: RGBAを1つの正規データにする（例: math::Vec4のBaseColor、Default=(1,1,1,1)）。`SetBaseColor/GetBaseColor/SetAlpha/GetAlpha` を設計。Alphaの非有限値・範囲外入力の扱いとHDR RGB可否は既存値域を確認し決定。現在のTintとBaseColorの意味が異なるShaderは明示マッピングする。
- [x] RU02-02: 旧SetRHITint・標準Shaderのu_Tint/u_Alpha/u_BaseColorFactorに限り互換経路を正規値へ委譲。RGBAの一部更新順序、最後の有効設定、型不一致診断を定義。`SetUniform` はCustom Shader用に維持し、同名Uniformの意味を全Shaderで強制変更しない。Legacy/RHI双方を別々に書き込む実装は禁止。
- [x] RU02-03: SurfaceTypeの明示設定はAlpha推論より優先。互換推論は既存標準契約のみでOpaque/Transparentを決定。Masked/AlphaCutoffは保持し、RU07まで未対応経路を明示する。
- [x] RU02-04: Renderer::DrawのSubmit時点で色/Surface分類を確定する、またはEntityごとのTint overrideを値で受け取るNamed Draw Parameterを追加。共有MaterialにView/Projection/Model/Tintを上書きせず、RendererのBindingでDrawごとの値を使用。行列と任意UniformのSnapshot寿命をRU07へ引継ぐ。
- [x] RU02-05: SceneGameの共有Materialの色設定、Comparison Sceneの二重設定、ExplicitCubeSceneDemo、DamBreak、LitMaterialFactory/glTFおよび他の標準色利用箇所を段階移行。
- [x] RU02-06: 既存Immediate Draw（Sandbox等）、Legacy Bind、Explicit Snapshotを壊さないようAdapterで接続。互換APIの削除はRU13。

**検証:** B1/B2、C1。CPU: Default、RGBA設定順、Alpha単独更新、SurfaceType明示設定・推論、Masked維持、独自同名Uniform非衝突、共有Materialで赤/緑/青の3 DrawをSubmit後描画して各値が保存されること、Draw後のMaterial変更で準備済みSnapshotが変化しないこと。G1/G2/G3: 固定Comparison、半透明影・水槽/Box色を確認。

**完了条件:** 標準Materialの設定1回でLegacy/Explicitが同じ値を取得し、共有MaterialからEntity固有Draw値が漏れない。既存Surface分類・独自Uniformの挙動を維持。具体的な色差は同一Scene/描画契約のGPU回帰で確認。

**注意:** 標準Shaderが異なるため、単なる変数名統合は不十分。Lit/Unlitの完全互換はRU07で行う。

#### RU02 実装契約・検証記録

- 正規のRGBAは `Material::GetBaseColor` に保存し、既定値は白。Alphaの有限値は0〜1に収め、非有限のRGBA設定は直前の有効値を維持する。頂点色補正などのため有限RGBは丸めない。旧 `SetRHITint`、組み込み `test.frag` の `u_Tint` / `u_Alpha`、組み込み `lit.frag` の `u_BaseColorFactor` はこの値へ委譲する。型不一致は診断して無視し、カスタムShaderの同名Uniformは通常のUniformとして扱う。ShaderなしのExplicit Materialは正規APIを使う。
- `Renderer::Draw` は正規色またはEntityの色OverrideとSurface分類を値で保存し、明示Surfaceは常にAlpha推論より優先する。Legacy Passは保存値をBindし、Camera/Model行列はRendererが描画時にUploadする。Explicit Passは同じ保存値をSnapshotへ渡す。SceneGameのEntity別色、比較Scene、Explicit Cube、Dam Break、Lit/glTF共通Factoryをこの経路へ接続した。
- Maskedの判定と既存LitのAlphaCutoffは保持し、ExplicitでのMasked描画はRU07まで既存どおり拒否する。カスタムUniform全体とLegacy Texture/PipelineのSnapshot化は後続RUの対象。個別のVulkan三角形デモの手動Tint APIは既存の0〜1入力制約を維持する。
- `--test-explicit-frame` に正規色、互換設定順、入力検証、明示分類、カスタム同名Uniform、および共有Materialによる3件のSubmitから生成したDraw Itemの回帰を追加した。LinuxのGCC C++20で変更翻訳単位の構文を確認し、native呼び出しを置き換えたモックで正規色・Legacy Bind・Renderer Submitの回帰を実行した。WindowsのB1/B2・C1とG1/G2/G3の実機は検証待ち。

### RU03 — Texture / Texture Asset

**目的・依存:** RU01/RU02。CPU decodeを維持し、GPU Texture生成とCacheをDevice単位で共通化する。旧Textureの利用者はAdapterで接続。

**主な対象ファイル:**
- `Renderer/Texture/Texture.h/.cpp`, `Renderer/RHI/RHITexture.h`, `RHIDevice.h`
- `Assets/TextureAsset.h/.cpp`, `TextureAssetImporter.h/.cpp`, `TextureAssetBatch.h/.cpp`, `Gltf/MaterialImporter.cpp`, `Gltf/GltfLitMaterialBridge.cpp`
- `Platform/OpenGL/OpenGLTexture.*`, `Platform/OpenGL/RHI/OpenGLRHITexture.*`, `Platform/DirectX12/DX12SceneRHITexture.h`, `Platform/Vulkan/VulkanSceneRHITexture.*`, `VulkanSceneTexture.*`
- `UI/Core/UITextureView.*`, `UI/Widgets/UIImage.*`, `UI/Rendering/ExplicitUIRenderer.*`, `OpenGLUIRenderer.*`、Font Atlas関連（RU00でパス特定）

**実装指示**

- [x] RU03-01: TextureFormat/Usage/Specification、RHI側のFormat/Usageを照合し正規記述を選ぶ。既存R8/RGB8/RGBA8/R32I/Depth24Stencil8の入力サイズ・native Format変換、mipの可否、行Pitch、色空間（linear/sRGB）をCapabilityで検証。未対応FormatをRGBA8等に黙って変換しない。
- [x] RU03-02: 画像decode済みPixelをCPU Assetに保持し、GPU生成をRHIDeviceへ集約。Worker decodeとRender/Main Thread finalizeの境界維持。Legacy Texture::Create/FinalizeRuntimeTextureは必要な間Adapterとして利用し、native IDへの上位依存を移行。
- [x] RU03-03: CPU Asset identity/内容Revision、Native Device sharing domain/Generation、Texture仕様をキーとするGPU Cacheを設計。既存TextureAssetManagerとExplicitUIRendererの独自cacheを利用/集約。Device再生成・Asset reload・未設定/失敗の扱いを明確にする。失敗生成を有効キャッシュとして記録しない。
- [x] RU03-04: UITextureViewはAsset参照または共通Resource Viewを公開。GetLegacyTexture/GetRHITextureとUIImageの2種のSetRenderTargetTextureを移行用に委譲。UV左上論理原点とResource originを保持し、Clip/Picking/DPIと二重反転しない。
- [x] RU03-05: Texture参照をMaterialの共通Bindingへ渡せる状態にする。白Fallbackは未設定、欠損/非互換Textureは診断して契約に従う。Sampler/Filtering/Wrapping/Mipは既存Shader依存から切り分け、必要機能をRU05/RU07へ接続する。
- [x] RU03-06: CPU decoded glTF baseColorを失わず、使用するDevice上のTextureに解決する。Font AtlasのR8/Alpha、動的更新、RenderTarget Sampled Viewは既存経路と並行して検証。

**検証:** B1/B2、UI C4、C1。CPU/Mockで同一Asset再利用・異Device分離・世代更新・失敗時retry、空Pixel/不正サイズ、Mip設定、UV mapping。G2/G3/G4/G5で上下非対称画像、Font、SVG、glTF BaseColor、RenderTargetの表示とDPI。新Texture形式のGPU readbackはCapabilityがある範囲で実施。

**完了条件:** 同一Assetから共通Textureを解決し、不必要な重複生成がなく、既存表示の色・Alpha・UV・Mip/Filterが維持される。Legacy生成経路が残る場合は許容callerと除去RUを台帳に明記。

**注意:** 既存RHITextureUsageは排他的enum。Sampled+RenderTarget等の拡張はRU08/RU12の必要性から段階設計し、既存シリアライズ・switchを全確認する。

#### RU03 実装契約・検証記録

- Formatの正本は `RHITextureFormat`。CPU入力は行paddingのない配列とし、必要byte数・overflowを検証する。OpenGLではR8/RGB8/RGBA8と用途に合うR32I/D24S8を扱い、転送時のUnpack Alignmentを復元する。DX12/Vulkanの一般Sampled TextureはRGBA8 UNORM・1 mip。現在の色計算を維持するためAssetの既定指定はLinearで、明示SRGB要求は全Backendで未対応とする。
- Decodeと共通AssetはGPUから独立し、AssetのRender/Main Thread解決がDeviceに生成を依頼する。Image Importer由来のMip要求は品質上の希望と明示し、非対応の場合のみ診断付きでベースレベルを選択する。厳密なMip指定や未対応Formatを変更して再試行しない。glTFの外部・埋め込み画像はdecode時にRGBA8を指定し、Base Color Assetを描画Snapshotへ引き継ぐ。白Textureは未設定時に使用する。
- Pixel内容とTexture仕様はAsset instance単位で固定する。GPU Cacheは同一Asset、同一native共有範囲で再利用し、生成Contextへ依存するTextureはその寿命も確認する。共有範囲終了時はCacheのGPU参照を外す。生成失敗は保持せず、Reloadは成功後にAssetを交換する。動的Texture更新とGPU転送同期は既存Resource経路を使う。
- OpenGLのLegacy Texture/Framebuffer、既存Font AtlasのRGBA/Alpha、UIImageのLegacy/RHI Targetは互換経路として使用する。UIのAssetと直接Textureの解決は `UITextureView` に集約し、UV原点の値および変換箇所は既存規約を使う。Sampler仕様拡張はRU05/RU07、Target共有と旧APIの整理はRU08/RU13。
- LinuxのGPU不要テストで埋め込みRGBAの行順、共有Device/cache、世代更新、Device終了時の解放、失敗後の再試行、不正サイズ、未対応形式/Mip/色空間、UVを確認した。モックDeviceを使った通常のRenderer Submit/Draw Item生成ではBase Color Assetの共有と失敗時の白Fallback拒否も確認した。WindowsのB1/B2・C1・C4とG2/G3/G4/G5は検証待ち。RGB8の行幅・GPU readbackの回帰をOpenGL GPU統合テストへ追加した。

### RU04 — Buffer / Mesh / Revision

**目的・依存:** RU01。CPU MeshGeometryからDevice上のVertex/Index Bufferを統一的に同期する。RU05/RU06による実描画接続まではLegacy VAO互換を保持。

**主な対象ファイル:**
- `Renderer/Buffer/VertexBuffer.*`, `IndexBuffer.*`, `VertexArray.*`, `BufferLayout.h`, `Renderer/Mesh/Mesh.h/.cpp`, `MeshGeometry.h`, `PrimitiveMeshFactory.*`, `Renderer/Mesh/Deformation/`
- `Renderer/RHI/RHIBuffer.h`, `RHITypes.h`, `RHIDevice.h`, `Renderer/Renderer.cpp`
- `Platform/OpenGL/RHI/OpenGLRHIBuffer.*`, `Platform/OpenGL/OpenGLVertexArray.*`, `Platform/DirectX12/DX12SceneRHIBuffer.h`, `Platform/Vulkan/VulkanSceneRHIBuffer.h`, `VulkanSceneBuffer.*`
- `Gltf/SkinnedMeshRuntime.*`, `Animation/SkeletalMeshDeformer.*`, SoftBody/Cloth/Fluid demo caller（実際の構成・呼び出し元確認後）

**実装指示**

- [x] RU04-01: MeshGeometryをCPU正本とし、Geometry usage / topology usage / Revision / Layoutを整理。現行Position3/Color3/UV2/Normal3の11-float転送契約を保持し、Padding/Alignmentに依存するreinterpret_castを避ける。
- [x] RU04-02: 名前付きGPU Resourceセット（Vertex/Index Buffer、Index Count、Layout、UploadedRevision、Device識別/Generation）をDevice単位で管理する案を確定。既存Meshの2種類のRevisionは移行期間のみ。OpenGL VAOはContext/Vertex layoutとBufferの関連をBackendが管理する。
- [x] RU04-03: BuildResources / SyncGeometry相当を共通生成・更新入口にする。Dynamic/Fixed Topologyでは頂点更新、Indexや頂点数・Topology変化時は容量/Index更新や再生成を明示判定。必要なDynamic Topologyの対象範囲はRU00で確定。それ以外は明示拒否しRevisionを進めない。
- [x] RU04-04: 生成途中失敗時にはVertex/Indexの両方が揃うまで交換しない。TrySetData失敗時は成功Revisionを進めず再試行。部分更新を旧描画が参照している場合はFrame Slot別Buffer、書き込み領域、GPU完了等を考慮し、実質的に旧状態を守れる方式を選ぶ。
- [x] RU04-05: PrepareQueuedMeshResourcesの同一Mesh重複準備防止を再利用。Scene/Layer/Deformation/SkinnedMeshの更新元を確認し、1 Frame内での重複uploadを計測、不要な再生成を避ける。
- [x] RU04-06: LegacyMeshResourceCreationのImmediate/DeferredをCPU生成とGPU準備の時点指定に置き換える。旧VertexArray直接生成Sandbox/Debug等はAdapterとして残り、RU06/RU10で移行。

**検証:** B1/B2、C1/C2/C5。Mockで空Geometry、Static、Fixed Dynamic、サイズ増減、Index範囲、同一Revision再利用、更新失敗・再試行、Device別Revision、古い世代。G2/G3/G6でCube/Floor、Wave、Cloth、Jelly、Skinning、SPH Dynamic Meshを比較。

**完了条件:** CPU Geometryから共通GPU Resourceが用意され、Revision成功判定がDevice別に正しい。更新失敗で不正Resource/古いRevisionを成功扱いしない。対象Dynamic Geometryの3 Backend更新を維持。

**注意:** すべてのMeshがCPU Geometryを持つとは限らない。GPU生成や低レベルMeshは別入口またはAdapterが必要。SoftBody Solverの変更はこのRUに含めない。

#### RU04 実装契約・検証記録

- CPU正本は `MeshGeometry`。Position3/Color3/UV2/Normal3 の11-float LayoutをMesh転送とScene/Picking Pipelineで共有し、C++ベクトル型のpaddingに依存しない。生成時に空Geometry、範囲外Index、Bufferのbyte数超過を拒否する。
- `Mesh::PrepareResources` はDevice共有範囲/Context互換性ごとの `MeshBufferSet` にVertex/Index、Index Count、Upload/Topology Revisionを保持する。VulkanのBufferは生成Context固有の同期規則に従う。Sceneの事前準備とRenderer Queueから同じ入口を呼び、同一Revisionでの再生成・再Uploadを省略する。Draw Snapshotには準備したDeviceのBufferとIndex Countを渡す。
- Deformerが使うDynamic/Fixed TopologyはサイズとIndex接続を維持して頂点だけ同期する。OpenGL/Vulkanは既存の同期付き更新を使い、失敗した場合はRevisionを進めない。DX12は書き換え非対応のVertex Bufferだけを交換し、変更のないIndex Bufferを再利用する。旧Submitの参照保持はContextの既存Frame Slotを使う。
- Dynamic/Dynamic Topologyでは、検証済みの頂点数・Index変更を `SetTopology` で明示できる。構造変更時は両Bufferの生成成功後に交換し、OpenGLでLegacy描画する場合は同じBufferを参照するVAOも構築する。固定トポロジーやStaticへの構造変更、無効なIndexは受理しない。既存DeformerのSolverと低レベルVAO直接描画は従来の経路を使う。
- LinuxのGCC C++20で静的確認し、GPU不要テストで無効入力、サイズ増減、Device/Context分離、固定更新の失敗と再試行、EBO再利用、同一Revisionの重複抑止、Draw SnapshotのDevice選択を確認した。WindowsのB1/B2・C1/C2/C5および実機でのVAO互換、G2/G3/G6、実際のUpload性能は検証待ち。

### RU05 — Shader / Graphics Pipeline

**目的・依存:** RU01/RU03/RU04。OpenGLに既存Graphics RHIの生成契約を実装し、Backend内でShaderとPipelineを解決できるようにする。

**主な対象ファイル:**
- `Renderer/RHI/RHIGraphicsPipeline.h`, `RHIGraphicsPipelineSpecification.h`, `RHIDevice.h`, `RHIShaderBinaryLoader.*`
- `Renderer/Pipeline/Pipeline.h/.cpp`, `SpecificationPipeline.h`, `Renderer/Shader/Shader.*`, `ShaderTypes.h`, `Assets/RHIShaderAsset.*`, `RHIShaderAssetImporter.*`
- `Platform/OpenGL/OpenGLPipeline.*`, `OpenGLShader.*`, `Platform/OpenGL/RHI/OpenGLRHIDevice.*`（共通GraphicsPipeline実装追加候補）
- `Platform/DirectX12/DX12SceneGraphicsPipeline.h`, `DX12SceneRHIDevice.h`, `Platform/Vulkan/VulkanGraphicsPipeline.*`, `VulkanSceneRHIDevice.*`, `Renderer/Renderer.cpp`, `Assets/Shaders/`（既存Scene/UI/Picking/Outline Shader）

**実装指示**

- [x] RU05-01: Shader Asset identity/Revision、Backend成果物（GLSL sourceまたは既存OpenGL Shader、DXIL、SPIR-V、Entry Point）、Vertex Input、Binding Layoutを分離。BinaryFormat列挙・IsValidForBackendをOpenGLに合わせ拡張し、DX12/Vulkanの検証を弱めない。
- [x] RU05-02: OpenGLRHIDevice::CreateGraphicsPipeline / GetGraphicsPipelineTargetを実装。既存OpenGLPipeline/Shaderを優先再利用。Target format/depth/sample、Vertex Input、Cull/FrontFace/DepthTest/DepthWrite/Blend/AlphaBlendMode/Topologyを共通仕様で検証。
- [x] RU05-03: Rendererの固定Vertex Layoutと実Shaderのlocation/semanticを照合（既存DXILのNORMAL入力とVulkan Shader差を考慮）。Draw用LayoutからBackend側変換を行い、UI/Debug/Picking用の異なる入力契約を混同しない。
- [x] RU05-04: Pipeline CacheのキーをShader identity+Revision、Layout、Binding Layout、固定機能state、RenderTarget互換情報、Device/Generationで定義。VulkanのRenderPass互換、OpenGL Context制約を加味。Shader再読込・Resize時の必要なInvalidation、旧PipelineのGPU寿命を保証。
- [x] RU05-05: Opaque/Transparent Pipeline、Debug、UI、Picking/Outlineの生成契約を既存Renderer関数から共通Cacheへ接続する準備。MaterialのSetPipeline/GetPipeline/ResolveSurfacePipelineは移行まで互換。RU07/RU09で責務を移す。
- [x] RU05-06: Shader compile/link/binary欠損、Layout不一致、非対応Targetを明示失敗。最初の垂直SliceはOpenGLの既存標準Unlit Shaderで共通Pipelineを生成・bindできること（描画命令接続はRU06）。

**検証:** B1/B2、C1。CPU/Mockで仕様検証、Cache key同一/相違、Shader revision、Target Format/Sample/Depth不一致、Generation変更、Creation failure。G2/G3/G4/G5: 既存DX12/Vulkan PSO、OpenGL shader compile/link、Mesh/UI/Debug/Picking Layoutの互換を確認。

**完了条件:** 3 Backendが共通仕様から対応Pipelineを生成し、非対応仕様を明示拒否できる。OpenGLの共通Graphics Pipeline生成が成立し、既存DX12/Vulkanの回帰がない。

**注意:** すべてのShaderを1種類のソース言語に統合することは本RUの成功条件ではない。既存Shaderを廃棄したり全マテリアルを同一Shaderに強制しない。

#### RU05 実装契約・検証記録

- Shader AssetはBackendごとにGLSL Stage Source、DXIL、SPIR-Vを選択し、Path・再読込世代・Entry Pointを成果物へ保持する。GLSLのEntry Pointは `main`。再読込でファイルを取得できなかった場合は既存Assetを保持し、GLSLの構文とlink可否はDeviceのPipeline生成時に判定する。
- OpenGLは既存Shaderのcompile/linkとPipelineの固定機能stateを再利用する。リンク後の有効な頂点入力を型・locationで照合し、Shaderが使わないMesh属性は保持できる。最初の対象はDefault Framebufferの1 sample、1頂点Binding、名前付きUniformを使う標準Unlit。任意のFBO、MSAA、複数Binding、整数Picking Targetへの生成はここでは明示拒否する。
- CacheはShader Asset Path/Revision/byte列・Entry Point、頂点/Shader Binding Layout、固定機能state、Target、共有DeviceとContext世代を比較する。名前ラベルは互換性に影響しない。弱参照Cacheのため従来どおりFrame SlotまたはBackendがGPU使用中のPipelineを保持する。VulkanのResizeはGPU完了後に、RenderPass再生成前にCacheと旧Pipelineを破棄する。DX12は同じTarget仕様のResizeでPSOを再利用できる。
- Mesa llvmpipe（Linux、OpenGL Core 4.5、EGLのソフトウェア描画）で既存Unlit GLSLのcompile/link、Opaque/Transparent Pipelineの生成・Bind、Cache同一性、Layout/GLSL/Targetの不一致の拒否を確認した。CPU回帰でShader再読込とCacheキー差分、旧世代とClear後の不一致を確認した。Windows B1/B2、C1全体、3 BackendでのG2/G3/G4/G5実機回帰は検証待ち。共通Draw命令への接続はRU06。

### RU06 — Graphics CommandList

**目的・依存:** RU05（RU01/RU04のResource契約）。RHISceneCommandListを基盤にGraphics commandを統一し、OpenGL用Adapterを実装。旧RHICommandListをDX12/Vulkanに新設しない。

**主な対象ファイル:**
- `Renderer/RHI/RHICommandList.h`, `RHISceneFrameLifecycle.h`, `RHIGraphicsPipeline.h`, `RHIBuffer.h`, `RHITypes.h`, `Renderer/RenderCommand.h/.cpp`
- `Platform/OpenGL/RHI/OpenGLRHICommandList.*`（共通Scene command Adapter候補）、`Platform/DirectX12/DX12SceneCommandList.h`, `Platform/Vulkan/VulkanSceneCommandList.*`
- `Renderer/RHI/RHISceneMeshRenderer.h/.cpp`, `Core/Tests/ExplicitSceneFrameSelfTests.cpp`

**実装指示**

- [x] RU06-01: 現行両CommandListの命令対応表を作成。BindPipeline/Buffer/Material、DrawIndexed、Viewport/Scissor、Transform/Entity ID、Clear、Pass、結果を共通契約へ整理。既存RHISceneCommandListを拡張してもよいが、別の同義インターフェースを作らない。
- [x] RU06-02: OpenGL共通Graphics commandを実装。RHI BufferからVAOをBackend/Context内で解決。OpenGL固有のstate query/capture/restoreはBackend Adapterに限定。Legacy Buffer/Texture/Uniformも段階移行のためAdapter越しに維持。
- [x] RU06-03: DrawIndexedのIndex Count/firstIndex（要素単位）、Index型、Buffer範囲、0件（旧APIの全件規則と新APIの意味を明示）、非Indexed Drawの必要範囲、Topologyを契約化。無効命令はnative drawを発行しない。
- [x] RU06-04: 共通Viewport/Scissorを左上原点実Pixelとして、OpenGLへの変換、負原点、0サイズ、Clipの交差、Scissor disableを定義。既存UIの左右/上下とState復元を維持。
- [x] RU06-05: Frame外Record、Pass外Draw、未Bind、別Device Resource、非対応Bindingを検出。既存bool/FrameResultで呼び出し側へ伝える。OpenGL即時発行済み命令を巻き戻せるとは仮定せず、失敗結果を正常Frameとして公開しない。
- [x] RU06-06: Default Targetの最小PassでOpenGL/Explicit共通のPipeline/Indexed Drawを成立させる。汎用Offscreen Attachment/TransitionはRU08、汎用複数Texture/Material BindingはRU07。
- [x] RU06-07: RenderCommandを移行用forwarderとし、Legacy State保存復元の利用者を追跡してRU10/RU13で整理する。GPU使用期間はRU01の契約に従う。

**検証:** B1/B2、C1。MockでBind/Draw順序、zero/firstIndex/out-of-range、負Viewport/Scissor、未対応命令、失敗後Draw抑止。G2/G4: 共通三角形/Indexed test、UI Clip、GL state漏れ、DX12/Vulkan Validation。

**完了条件:** 最小Scene drawを3 Backendで同一の共通Command契約から発行でき、失敗・Resource互換・範囲・座標系が明確。旧CommandListは移行専用であることが台帳に示される。

**注意:** Shader固有の名前付きUniformを無条件に新RHIへ漏らさずBinding Layoutへマップする。Frame Lifecycleの変更はRU11の対象。

#### RU06 実装契約・検証記録

| 項目 | Legacy OpenGL | 共通 `RHISceneCommandList` |
| --- | --- | --- |
| Pipeline / Buffer | Legacy Pipeline と VertexArray を Bind | RHI Graphics Pipeline と Vertex/Index Buffer を Bind。OpenGL Adapter が現在の Context 上で VAO を準備する。 |
| Material / Transform / Entity ID | Shader Uniform を個別に更新 | Material Snapshot、Draw Transform、Picking の Entity ID を個別命令で渡す。OpenGL Default の標準 Unlit では Tint・Alpha・Transform を反映する。 |
| Draw | 旧 API の全件指定を維持 | UInt32 Index の明示件数と要素単位の `firstIndex` を使用する。件数 0、範囲外、不完全な Triangle/Line を拒否する。非 Indexed Draw は RU12。 |
| Viewport / Scissor | OpenGL の左下原点 | 左上原点の実 Pixel を使用する。Viewport は正サイズかつ対象内に限定し、Scissor は対象との交差を取る。空の Scissor は描画範囲なし、`DisableScissor` は全域。 |
| Clear / Pass / 結果 | 既存 Context と void 命令 | Frame 内の対象 Graphics Pass で記録。Color Clear は Scissor に関わらず対象全体を消去する。無効命令は失敗を返し、失敗した Frame は Present しない。 |

- `RenderCommand::CreateSceneCommandList` から OpenGL Default Pass を取得できる。Adapter は Frame 終了時と失敗時に GL 状態を復元する。既存の Legacy State 経路の利用元は OpenGL UI、Sandbox、デバッグ描画などで、RU10/RU13 の移行対象とする。
- OpenGL の汎用 Material/Texture Binding は RU07、Offscreen Pass は RU08。Index 値が頂点を参照できることは Mesh 作成側の検証範囲とする。
- CPU 回帰と Mesa llvmpipe（Linux、OpenGL Core 4.5、EGL）で、要素単位の `firstIndex`、左上 Scissor と画素の読み戻し、GL 状態復元、無効命令後の Draw と Present の抑止を確認した。Windows B1/B2、C1 全体と OpenGL/DX12/Vulkan の実機 G2/G4 は検証待ち。

### RU07 — Material Snapshot / Shader Binding

**目的・依存:** RU02/RU03/RU05/RU06。標準Materialと独自ShaderのBindingを一つの描画Snapshot契約に接続し、既存Explicitの最小Tint/Texture/SurfaceType制限を解消する。

**主な対象ファイル:** `Renderer/Material/Material.*`, `LitMaterialFactory.*`, `Renderer/RHI/RHIMaterialProperties.h`, `RHIGraphicsPipelineSpecification.h`, `RHISceneFrameLifecycle.h`, `RHISceneMeshRenderer.h`, `Renderer/Renderer.*`, `RHISceneDrawItemBuilder.*`, `Assets/RHIShaderAsset.*`, `Gltf/GltfLitMaterialBridge.*`, `Gltf/MaterialImporter.*`, `Assets/Shaders/` の標準Mesh/Lit/Masked/Picking shader、各BackendのBinding実装。

**実装指示**

- [x] RU07-01: 既存RHIMaterialPropertiesを拡張/移管する形でBaseColor、SurfaceType、AlphaCutoff、用途付きTexture Binding、Shader/Parameter Layout、必要なMaterial Render Stateを表現。値の正本とGPU向け不変Snapshotを分け、不要な重複型を作らない。Shader固有のUniformValueはLayoutと型で検証する。
- [x] RU07-02: 白Texture等の既定値は用途ごとに定義し、未設定とロード/Binding失敗、異Deviceを区別する。Texture bindingは名前/slotの移行対応表、Texture/Sampler、複数Textureのスロット衝突、Shader側Bindingを検証する。
- [x] RU07-03: 既存UnlitとDirectional Lit/glTF BaseColor、AlphaCutoffを3 Backendで扱う最小Shader featureを選定・実装。MaskedはOpaque側のDepthWrite/Blend契約とfragment discard/cutoffを使用し、Picking/Outlineで透明部分の扱いを整合させる。未対応の任意Shaderは明示エラーまたは承認済みの明示Fallback。
- [x] RU07-04: Material SnapshotをSubmitした時点のMaterial値、Draw Parameter、Resource refs、Shader identity/revisionと対応するLayoutで構成。Dynamic object constants（Model/View/Projection、Tint override、ID）はDraw ItemまたはFrame/Pass側に保持し、Material値を上書きしない。
- [x] RU07-05: Renderer側でPipeline/Material Bindingを解決し、Legacy Bind / BindForSurfaceはAdapterとして同じ正本から値を生成。DX12/Vulkan DescriptorやConstant Bufferの準備はBeginFrame前を原則とし、Frame中の更新・参照寿命をRU01/RU06と一致させる。
- [x] RU07-06: 既存SnapshotのMasked拒否を削除するのはShader・Pipeline・対象Passの回帰が通ってから。関連する未対応診断を必要に応じ更新。

**検証:** B1/B2、C1/C4。CPU: Material snapshot不変性、Texture0/1、欠落/重複Binding、型不一致、AlphaCutoffの境界、Pipeline選択、Per-draw override。G2/G3/G5: 同一Unlit/Litの参照色、RGBA Texture、glTFのOPAQUE/MASK/BLEND、Picking対象とDepth、透明の比較。Driver validationでBinding不一致がないこと。

**完了条件:** 対象標準Materialが3 Backendで同一の意味を持ち、明示SurfaceTypeを尊重し、Masked・透明の仕様を満たす。未対応Custom Shaderは診断付きで明示拒否。Legacy/Explicitで別々にMaterial値を設定する必要がない。

**注意:** 光源・PBR・Shader reflectionの全面再設計はしない。Material SnapshotのGPUコピーとCPU保持をどこまで分割するかは計測を基に決定。

#### RU07 実装契約・検証記録

| 項目 | 契約 |
| --- | --- |
| 正本とSnapshot | `Material` が種別（Unlit / Directional Lit / Custom）、Base Color、SurfaceType、AlphaCutoff、Directional Light、Base Color Textureを保持する。`GetRHIProperties` はSubmit時の値を `RHIMaterialProperties` へコピーし、以後のMaterial変更は登録済みDrawへ影響しない。 |
| Uniform名の対応 | 標準Shaderの `u_Tint` / `u_Alpha` / `u_BaseColorFactor` / `u_Light*` / `u_AlphaCutoff` は正本の値へ変換する。型違い・非有限値は診断して直前の値を維持する。`u_HasBaseColorTexture` / `u_AlphaMaskEnabled` は正本から導出する。 |
| Texture | 用途はBase Colorだけで、名前は `u_BaseColorTexture`、slotは0。負のslotと使用中slotへの別名の登録は拒否する。未設定は白Texture、設定済みで解決できないTextureと異DeviceのTextureは失敗とする。 |
| Drawごとの値 | Clip変換、World Normal行列、Entity ID、解決済みPipelineは `RHISceneDrawItem` が保持する。色のoverrideはSubmit時にSnapshotへ反映し、共有Materialを変更しない。 |
| Pipeline選択 | `RHIMaterialPipelines` がMaterial種別とSurfaceTypeから選ぶ。MaskedはOpaqueと同じDepth書き込み・Blend無効。UnlitのCullは従来の設定、Directional LitはLegacyと同じBack Cull。 |
| 定数の渡し方 | `RHISceneMaterialConstants`（96 byte）。DX12はRoot Constant `b3`、Vulkanは `set = 1` のDynamic Uniform Buffer（Frame Slot別、件数はBeginFrame前に予約）、OpenGLは名前付きUniform。標準Unlitの既存Bindingは変更しない。 |
| Picking / Outline | Maskedは通常描画と同じCutoffで透明部分を除外する。OpenGL Editorの既存Passにも同じ条件を渡す。 |
| 未対応 | 任意Shader・任意ParameterのMaterialはExplicit経路で診断付きで拒否する。対応するPipelineがない場合も、標準Unlitへ置き換えずFrameの準備を失敗させる。 |

- 通常のOpenGL SceneはLegacy Queueで描画しており、独自ShaderのUniform全体とLegacy TextureはSubmit時にコピーしない。Queueの統合とともにRU09で扱う。Offscreen PassでのOpenGL共通経路はRU08。
- `Platform/Vulkan/VulkanSceneTriangleDemo` は専用Shaderのデモであり、Masked・Directional Lit・任意Shaderを引き続き拒否する。
- DX12用の `SceneMaterial.*.dxil` は未コミット。通常のx64ビルドで `BuildSceneMaterial.ps1` が生成する。
- CPU回帰（Linux、clang 18）: Snapshot不変性、AlphaCutoffの境界、型不一致、slotの重複・負値、Texture未設定と解決失敗と異Device、Pipeline選択、Drawごとの切り替え、Picking / Outlineの命令順、法線行列、未対応Materialの拒否を確認した。
- ソフトウェアGPU（Mesa llvmpipe）: OpenGLとVulkanで、Unlit Masked、Directional Lit、Lit Maskedを同じ期待色と画素単位で比較し、誤差2/255以内で一致した。VulkanはResize後の再描画とMasked Pickingも確認し、同期検証を有効にしたValidation Layerのエラーは0件。
- 検証待ち: Windows B1/B2、C1/C4全体、DX12のShader生成と描画、実機GPUでのG2/G3/G5（glTFのOPAQUE / MASK / BLEND、Editorでの選択とOutlineを含む）。

### RU08 — RenderTarget / Render Pass

**目的・依存:** RU01/RU03/RU06。既存DX12/VulkanのOffscreen/非同期Picking/Outlineを利用し、OpenGL Framebufferに共通Target契約を与える。Editor側の最小縦断移行を行う（RU09でScene Queueを統一）。

**主な対象ファイル:**
- `Renderer/Framebuffer.h/.cpp`, `Renderer/RHI/RHIOffscreenRenderTarget.h/.cpp`, `RHIDevice.h`, `RHIGraphicsPipelineSpecification.h`, `RHISceneFrameLifecycle.h`, `RHITexture.h`
- `Platform/OpenGL/OpenGLFramebuffer.*`, `Platform/OpenGL/RHI/OpenGLRHIDevice.*`, `OpenGLRHICommandList.*`（共通Target実装候補）
- `Platform/DirectX12/DX12OffscreenRenderTarget.*`, `DX12SceneRuntime.*`, `DX12SceneContext.*`
- `Platform/Vulkan/VulkanOffscreenRenderTarget.*`, `VulkanSceneRenderTarget.*`, `VulkanSceneRuntime.*`, `VulkanSceneContext.*`, `VulkanSceneCommandList.*`
- `Editor/EditorLayer.*`, `EditorEntityPicking.*`, `EditorSelectionOutline.*`, `Editor/Panels/EditorViewportRavenPanel.*`, `UI/Core/UITextureView.*`, `UI/Widgets/UIImage.*`, `Core/Tests/ExplicitSceneFrameSelfTests.cpp`, `Editor/Tests/EditorViewportGeometrySelfTests.cpp`

**実装指示**

- [x] RU08-01: Swapchain TargetとOffscreen Targetの共通仕様（Color/Depth、整数Picking、Sample Count、Clear/Load/Store、Format/usage、Size、利用状態）を整理。まず現在のColor+Depth+Pickingを対象とし、General MRT/MSAAはCapabilityと必要範囲を確定してから実装する。
- [x] RU08-02: OpenGLRHIDevice::CreateOffscreenRenderTargetにFramebuffer/native TextureをBackend内部で利用する共通実装を追加。Framebuffer外部利用はAdapterで維持し、RenderTargetのSampled Texture参照を共通化する。Legacy APIのReadPixelは当面互換。
- [x] RU08-03: Begin/End RenderTarget、Clear、Viewport、Load/Store、Attachment read/write・Sample可能状態への遷移をGraphics Commandへ接続。Pass nesting/同一Subresource read/writeの制約を明示。例外時・失敗時に誤ってSwapchainへ描画しない。
- [x] RU08-04: Target寸法不変/Resize新規作成・成功後交換の現行Explicit契約をOpenGLも含めて維持。旧Target/TextureをDrawList・Frame/Fenceが保持、Pipeline CacheのTarget互換とGenerationを確認。0サイズ/最小化では再生成しない。
- [x] RU08-05: PickingのRequest/Sequence/Publish/Consumeを再利用。座標原点、R32I符号、Scene・Entityの世代、空Hit、連続Click/Resize/Scene切替時の古いreadback破棄を統一。OpenGLの同期readbackが残る場合も同じ要求/結果契約で返し、非同期であると偽らない。GPU性能差は記録する。
- [x] RU08-06: EditorLayerのScene/Game Viewへの共通Targetを最小範囲で接続。Selection Outline、Gizmo、Raven UI表示、補助WindowのSamplingを維持。Editorの旧分岐を段階的に撤去し、UI rendererの全面移行はRU10。
- [x] RU08-07: Multi-passに必要なSampledとAttachmentの兼用、Resource Transition/Visibilityの契約をRU12へ引き継ぐ。汎用Render Graphは導入しない。

**検証:** B1/B2、C1/C3/C4。CPU: invalid Size/Format、0寸法、Resizeの交換失敗、readback sequence、Entity世代、UI pixel mapping。G5: Scene/Game View、Picking/Outline、Resize/Minimize/Restore、Dock分離/復帰、上下非対称Texture、異DPI。Editor picking/OutlineのGPU Readbackが可能なテストは同一参照値と比較。

**完了条件:** 3 Backendが共通Target契約でScene/Game Viewを描画し、Picking、Outline、Resize、UI Samplingが成立。旧Targetの寿命と誤Pick防止が保証され、未対応MSAA/MRT等は仕様表に明記。

**注意:** R32I Picking Shaderと通常RGBA ShaderのPipeline互換を混同しない。同期readbackを全Frame実行してCPU/GPUを不必要に待たせない。

#### RU08 実装契約・検証記録

| 項目 | 契約 |
| --- | --- |
| Target構成 | `RHIOffscreenRenderTarget` はColor（RGBA8、必須）1枚、Depth（任意）、整数Picking（R32I、任意）で固定する。寸法は生成後に変えない。Swapchain Targetは従来どおりFrame Lifecycleが所有し、この型では表さない。 |
| Load / Store | ColorはPass開始時にClear、終了時にStoreする。Depthは開始時に1.0でClearし、同じPass内のPickingへ引き継ぐ。終了後のDepthは保証しない。PickingはPicking Pass開始時に-1でClearし、要求された1 Pixelだけを読み戻す。 |
| 未対応 | 複数Color Attachment（MRT）は設定項目を持たない。Multisample（MSAA）は `SampleCount` が1以外の生成要求を拒否する。RGBA8以外のColor、0寸法、Deviceの上限を超える寸法、非有限のClear色も拒否する。 |
| Pass | `BeginOffscreenRenderTarget` から `EndOffscreenRenderTarget` まで。入れ子は拒否する。Colorを参照できるのはEndの成功後で、書き込み中のColorを同じPassのTextureとして使う描画は3 Backendとも拒否する。 |
| 失敗時 | OpenGLは終了・中断のどちらでもDefault Framebufferへ戻し、Viewport、Scissor、Write Maskを復元する。共通Scene命令ではPassを閉じずにFrameを終えると失敗になる。Legacy Queueでは、Passを開始できない場合にSceneを描画しない。 |
| 座標 | Viewport、Scissor、Pickingは3 Backendとも左上原点。`GetColorOrigin` がTexture上端の向き（OpenGLは下端が先頭、DX12/Vulkanは上端が先頭）を返し、UIだけがこれを使う。 |
| Resize | 新しい寸法のTargetを生成し、成功後にRefを交換する。失敗時は旧Targetを保持する。UIの0寸法と最小化は新しい寸法要求にならない。 |
| Picking | 要求、Sequence、結果を3 Backendで共通化した。OpenGLは同期Readbackで、要求があったFrameだけGPUの完了を待つ。DX12/Vulkanは従来の非同期Readback。結果はどのBackendも後のUpdateで選択へ適用する。 |
| 世代 | 要求時と描画時にEntityのGenerationを記録し、結果適用時に一致した生存Entityだけを選択する。ResizeとScene切り替えでは記録と未処理の要求を破棄する。 |

- `Framebuffer` の公開APIと `ReadPixel` は、Editor以外の利用のため維持する。`OpenGLOffscreenRenderTarget` がこれを内部で使用する。
- 通常のOpenGL SceneはLegacy Queueのまま、共通Targetへ描画する。Queueの統合はRU09。
- **RU12への引き継ぎ:** 同じTextureをAttachmentとSampledに使えるのは、別々のPassに分けた場合だけである。OpenGLはPassの分離、DX12は `RENDER_TARGET` と `PIXEL_SHADER_RESOURCE` の遷移、VulkanはImage LayoutとRender Passで可視性を保証する。Depthの参照、複数Color、部分Subresource、Load（既存内容の維持）、Computeとの受け渡しは契約に含まれない。`FluidSurfaceRenderer` は独自のFramebufferを直接切り替え、終了前に開始時の描画先へ戻す。共通Passへの移行はRU12で扱う。
- CPU回帰（Linux、clang 18）: Target設定の拒否条件、Readback Sequence、Scene切り替え、Generationの再利用、UI座標変換を確認した。
- ソフトウェアGPU（Mesa llvmpipe）: OpenGLで、上下非対称の描画、Picking、Resize、GL状態の復元、失敗時にWindowへ描画しないことを画素で確認した。VulkanはMaterial描画とPickingの既存テストを、同期検証を含むValidation Layerのエラー0件で通過した。
- 一時的な検証用Windowを使い、`EditorBackendComparisonScene` をEditorLayer込みでOpenGLとVulkanの両方で実行した。同じ20点のPickingがすべて同じEntityを返し、クリック選択、Outline、Gizmo、Window Resizeも動作した。Deviceの上限を超えるResizeでは生成に失敗し、旧Targetが残ることも確認した。この検証用コードはリポジトリに含めていない。
- 検証待ち: Windows B1/B2、C1/C3/C4全体、DX12の描画、実機GPUでのG5（Dock分離と復帰、最小化と復元、異DPI、補助Window）、GPU性能差。

### RU09 — Scene Renderer / Queue

**目的・依存:** RU04/RU06/RU07/RU08。通常Sceneの上位公開APIからLegacy/Explicitの選択をなくし、同じDraw ItemとPass/Sorting/Statsを扱う。

**主な対象ファイル:** `Renderer/Renderer.h/.cpp`, `RendererFrameDiagnostics.*`, `Renderer/RenderCommand.*`, `Renderer/RHI/RHISceneDrawItemBuilder.*`, `RHISceneMeshRenderer.*`, `RHIMaterialProperties.h`, `Scene/Scene.*`, `SceneGame.*`, `SceneViewportRenderer.h`, `Scene/Debug/EditorBackendComparisonScene.*`, `Editor/EditorLayer.*`, `Platform/DirectX12/DX12SceneRuntime.*`, `Platform/Vulkan/VulkanSceneRuntime.*`, `Core/Tests/ExplicitSceneFrameSelfTests.cpp` と実際に利用するDemo/Layer。

**実装指示**

- [x] RU09-01: BeginScene/Draw/EndSceneとRendererのCamera Contextを、共通Submission Queue、Submit時点のMaterial/Transform/Entity ID/Sort情報、PrepareFrameのResource解決、確定済みDraw Itemへ接続。Scene切替・main/offscreen複数QueueのSnapshotは混同しない。
- [x] RU09-02: Draw ItemごとのMaterial/Shader/Vertex LayoutからPipelineを解決し、Opaque/Masked/Transparent別Passを生成。Depth/Blend/AlphaBlendの契約をRU07と一致させ、Transparent Drawを遠方から安定ソートする。GPU依存のPipeline切替はRendererが管理。
- [x] RU09-03: 透明ソートの共通関数を実装。既存OpenGLのAABB最奥Depth案を比較し、回転、非一様Scale、同一Depth、空Bounds、Camera位置/向き、実描画の不正値をテストして規則を確定。Explicitの中心Depthと符号の違いをなくし、Sortを1箇所で実施。
- [x] RU09-04: Draw/PassごとのStatsを実発行命令から集計。Line/PointをTriangle Countへ含めない。失敗・Skipped/未対応Drawを成功として計上しない。Main/Offscreen/補助Windowの集計範囲を明記し、既存Diagnosticsと比較。
- [x] RU09-05: SceneGame / Comparison / ExplicitCube / Editor / Sandbox / Dynamic Meshの通常描画entryを共通化。IsExplicitSceneMode/HasLegacyPipelineで通常Sceneが独自分岐する箇所を段階移行。旧即時描画はRU10/RU12の特殊用途に限定し、対応表を更新。
- [x] RU09-06: Frame開始・終了・PresentをScene Rendererが独自に重複発行しないことを確認。現行RuntimeのFinishActiveFrameの所有はRU11で一本化し、移行時には二重呼び出ししない。失敗時QueueとPrepared Snapshotを破棄。

**検証:** B1/B2、C1/C2/C3。Mockで同一のDraw Item/順序/Depth/Blend/Stats、AABB最奥vs中心の順序差、共有Material、Scene切替/Offscreen captureとSubmit失敗。G1/G2/G3/G5で静的・動的Scene、Lit/Masked/透明、Editor Viewport/Picking/Outlineを比較。

**完了条件:** 3 Backendの通常Sceneは同じ公開APIと同じDraw Item/ソート/Surface分類を利用し、上位Sceneの描画分岐に依存しない。複数ViewとShaderが仕様どおり描画され、計測カウンタが実際のDrawと一致する。

**注意:** Draw Call削減やバッチ化を理由にTransparent順序やEntity ID、Pickingを変更しない。Render Graph/ECS刷新を同じRUに混ぜない。

#### RU09 実装契約・検証記録

| 項目 | 契約 |
| --- | --- |
| 描画経路 | 通常Sceneは3 Backendとも `Renderer::BeginScene/Draw/EndScene` → `PrepareRHISceneFrame` → `RHISceneDrawItem` → `RHISceneMeshRenderer` で描く。DX12/VulkanはFrameの描画時、OpenGLは `EndScene` で記録する。OpenGLはScene Viewなど、`RenderCommand` が開いたoff-screen Passの内側にも記録できる。 |
| Snapshot | Submit時にMaterialの値、Transform、Entity ID、Pipelineの参照を保存する。Queueは `BeginScene` と準備の完了で空になり、別のScene・Viewの描画と混ざらない。 |
| Pipeline選択 | `RHIScenePipelineCache` が、MaterialのTopology、Cull、FrontFace、DepthTest、DepthCompareと標準Shaderの種別からDrawごとに選ぶ。DepthWriteとBlendはMaterialの値ではなくSurface分類で決める。Pipelineを持たないMaterialはRuntimeの既定Pipelineを使う。 |
| 描画順 | Opaque/Maskedは登録順。Transparentは、Local AABBの8頂点のうち最も奥の点までのView空間の深さで遠い順に並べ、同じ深さは登録順を保つ。並べ替えは `RHISceneMeshRenderer::BuildDrawOrder` だけで行う。Boundsを取得できないMeshはEntity原点を使う。 |
| 不正値 | 変換行列が非有限のDrawは、登録時に診断を1回出して除外する。深さが非有限のDraw Itemは最も遠い扱いにする。Indexが0件のMeshは登録しない。 |
| 統計 | 発行に成功したDrawだけを、Main、off-screen（Scene/Game View、Outline、Pickingを含む）、補助Windowに分けて数え、合計も保持する。DX12/VulkanはPresentまで成功したFrameだけを反映する。Triangle Listだけを三角形数へ加える。Editorの表示は直前に完了したFrameの値を使う。 |
| 失敗時 | Draw Itemの準備か記録に失敗すると、QueueとDraw Itemを破棄してFrameを中断する。一部だけを描いたFrameは表示しない。OpenGLもDX12/Vulkanと同じ結果になる。 |
| Frame境界 | Begin/End/PresentはApplicationとRuntimeが所有する。OpenGLのScene記録は `OpenGLSceneFrameLifecycle::FinishRecording` で記録だけを終え、Frameを閉じない。 |
| Sceneの共通入口 | `Renderer::ClearSceneTarget`、`ResizeSceneViewport`、`CreateUnlitScenePipeline` がBackendの違いを吸収する。DX12/VulkanのClear色はRuntimeの設定を使い、Sceneが渡す色は使わない（従来どおり）。 |

**Legacy描画の残存対応表**

| 対象 | 条件・理由 | 移行先 |
| --- | --- | --- |
| Scene QueueのLegacy描画（OpenGLのみ） | 独自Shaderまたは共通契約にないUniformを持つMaterial、`MeshGeometry` を持たないMesh、TrianglesとLines以外のTopology、寿命を追跡しない外部Context。理由ごとに1回診断を出す。描画順は共通Draw Itemと合わせて決める。 | RU13で削除 |
| OpenGLのPicking / Selection Outline | 専用ShaderのMaterialで描く。Pickingは通常描画と深度を一致させるため、同じ式のClip行列を使う。 | RU13で共通Draw Itemへ移行 |
| `FluidSPHDemoLayer` のResident粒子描画 | GLを直接呼ぶため、統計に含まれない。計算用のGPUSPHにHLSLがなく、OpenGL専用の例外として残す。`FluidSurfaceRenderer` はRU12で共通RHIへ移行した。 | RU13で残すと決定 |
| `SandboxLayer` | 即時描画の検証用Layer。`main.cpp` はHeaderを参照するだけで、生成していない。 | RU13で削除 |

- **表示の変更点:** DX12/Vulkanの透明ソートはBoundsの中心から最も奥の点へ変わり、MaterialのCullとDepthCompareが反映される。OpenGLの半透明は、描画先のAlphaへの合成式が他Backendと同じSource Overになる。RGBの式は変わらない。
- `SceneGame` が読み込んでいた `mountain1.png` のTextureは、どのMaterialも参照していなかったため、Sceneでの保持を取りやめた。
- CPU回帰（Linux、clang 18）: 描画順（回転、非一様Scale、鏡映、Camera位置・向き、同じ深さ、空Bounds、非有限値）、統計の区分と失敗時の除外、Pipeline選択、共有Material、Scene切り替え、準備失敗時の破棄、記録だけを終えたFrameの継続を確認した。
- ソフトウェアGPU（Mesa llvmpipe）: OpenGLの新しい統合テストで、従来経路との色差が各成分1以下であること、共通描画の間にLegacy描画を挟んだ透明順、off-screen Viewへの描画、Frame破棄と次Frameでの復帰を確認した。VulkanはMaterial描画、Picking、補助Windowの既存テストをValidation Layerのエラー0件で通過した。
- 一時的な検証用Windowで8種のScene（`SceneGame`、Dam Break、Joule Heating、Thermal Contact、Astro Orbit、Charged Particle、Yee Wave、SoftBody Squeeze）をOpenGLとVulkanで実行した。OpenGLは同じ状態のSceneを従来経路と共通経路で続けて描き、5種は色差が各成分1以下だった。2以上の差が出た色成分（全3,072,000件中）は `SceneGame` が597件、Joule Heatingが3件、Dam Breakが231件。Dam Breakは従来経路同士の比較でも216件の差が出る。`SceneGame` とJoule Heatingの差の原因は特定していない。
- 同じWindowでEditorLayer込みの `EditorBackendComparisonScene` を実行し、20点のPickingがOpenGLとVulkanで同じEntityを返した。Scene Viewの画素は、RU08時点と比べてVulkanが同一、OpenGLが色差1以下だった。検証用コードはリポジトリに含めていない。
- CPU時間: 338 Drawの場面をllvmpipeで計測したが、最適化ビルドの2回の結果で従来経路と共通経路の大小が逆になり、差を判定できなかった。
- 検証待ち: Windows B1/B2、C1/C2/C3全体、DX12の描画、実機GPUでのG1/G2/G3/G5、実機での性能差。

### RU10 — Raven UI / Debug描画

**目的・依存:** RU08/RU09。既存UI CPU tessellation、Debug Queueを再利用し、GPU Submissionを共通Graphics RHIへ移行。実機でのEditor/Runtime回帰を重視。

**主な対象ファイル:**
- `UI/Rendering/UIRenderer.*`, `UIGeometryBuilder.*`, `UITessellator.*`, `OpenGLUIRenderer.*`, `ExplicitUIRenderer.*`
- `UI/Core/UIDrawList.*`, `UIContext.*`, `UITextureView.*`, `UI/Widgets/UIImage.*`、既存Font Atlas
- `Physics/Debug/PhysicsDebugRenderer.*`, `PhysicsDebugRendererCameraContext.cpp`, `DebugTextOverlay.*`, `Animation/Debug/AnimationDebugOverlayRenderer.*`, `Renderer/Renderer.*`
- `Editor/EditorLayer.*`, `Editor/Panels/EditorViewportRavenPanel.*`, `Core/Application.*`、関連UI SelfTest。

**実装指示**

- [x] RU10-01: UIGeometryBuilderを共通CPU入力とし、Vertex/Index/Batch/Clip/Texture/Logical sizeをRHI Draw Itemへ変換。OpenGL側の既存Texture解決とState保存復元の利用箇所を共通契約に移し、native stateはBackend境界に限定。
- [x] RU10-02: UI Shader/Pipeline、Alpha合成（SourceOver/SourceAlphaWeighted）、順序、Clip、firstIndex、DPI/Framebuffer scaling、Image UV原点を仕様化。通常SceneとUIが同一Frameで互いの状態を汚さない。Move/Resize/CloseしたWindowでstale UI参照を使用しない。
- [x] RU10-03: MainとAuxiliaryのUIContext、Texture/Font共有、Window固有Pipeline/Swapchain互換をRU01/RU08に従い接続。画像未設定と生成失敗を区別。
- [x] RU10-04: PhysicsDebugRenderer/AnimationDebugOverlayRendererのLine/Geometryを共通CPU Queueへ登録し、Legacy即時描画をAdapterへ移す。World DebugのDepth有効/無効選択とScreen OverlayのDepth無効を分離し、Viewport/Camera情報を共通に取得。
- [x] RU10-05: Vertex/IndexのFrame単位再利用・容量管理を観測し、正確性を維持して必要なら最小限のreuse。UI DrawList lifetimeやGPU参照中のBuffer上書きに注意。Descriptor/Texture cacheの再利用はRuntime/Device世代と整合。
- [x] RU10-06: 旧OpenGL UIやDebugの直接State queryを除去可能な範囲だけ移行。Dear ImGui撤去状態を維持。独立したFluid Surface等の特殊PassはRU12まで明示的例外として残す。

**検証:** B1/B2、UI C4/C1、C5。G4/G5: Title/HUD、Font Atlas（日本語含む）、SVG、Image、Clip、Scroll、Focus/IME、Dock/分離/復帰、異DPI、Viewport画像。Physics AABB/OBB/接触点/法線/Solver Stats、Animation骨格/Overlayを有効・無効で比較。3D stateの復元、LineがTriangle Countに含まれないことを確認。

**完了条件:** 3 BackendのRaven UI/Debugが同じ描画Queue/Resource/Command契約から動作し、従来のDraw/Clip順、Depth、Alpha、DPI、複数Windowを維持する。UIのCPUデータ構造の無関係な変更なし。

**注意:** 固定機能stateの復元不足は後続描画の不具合になる。GPU対応だけでWidget/Input/IMEの動作を保証しない。

#### RU10 実装契約・検証記録

| 項目 | 契約 |
| --- | --- |
| UIの描画経路 | 3 Backendとも `UIGeometryBuilder` → `ExplicitUIRenderer::Prepare/Draw` → `RHISceneCommandList` で描く。DX12/VulkanはRuntimeのFrame内、OpenGLは `UIContext::EndFrame` から `OpenGLUIRenderer` が `RenderCommand::RecordScene` で記録する。 |
| Shader / Alpha | OpenGLのUI Shaderは `Vertex/UI.vert` と `Fragment/UI.frag`。標準ShaderのUniform名を使う。合成は従来と同じ `SourceAlphaWeighted`、描画順は登録順。 |
| 座標 / Clip / UV | 頂点は論理座標、ClipはFramebufferの左上原点の画素。画像UVは左上原点で、下端原点のResourceは `UITextureView` が変換する。OpenGLでUIの寸法がWindowより大きい場合は、Windowの寸法で描く。 |
| 状態の分離 | OpenGLのUIは直前の描画先によらずWindowの既定Framebufferへ描き、描画先と固定機能の状態を呼び出し前へ戻す。 |
| 補助Window | OpenGLはWindowごとのFrameへ記録する（Frameの所有は、RU11で `WindowManager` から `OpenGLSceneRuntime` へ移した）。描画に失敗した補助Windowは、DX12/Vulkanと同じく閉じてTabを元へ戻す。UI Bufferと描画PipelineはWindowごとに所有する。 |
| 画像 | 未設定の画像は描画命令を作らない。GPU Resourceを用意できない画像は、診断を1回出してその画像だけを省き、他のUIを描く。生成に失敗したAssetのUploadは繰り返さない。 |
| Debug線 | `Renderer::SubmitDebugLines` へ登録し、登録順に描く。`DebugLineDepth::Tested` はSceneの深度と比較し（LessEqual）、`Overlay` は比較しない。どちらも深度を書き込まない。画面上の文字は常に `Overlay`。World DebugはPhysics Debugの「Hide Lines Behind Objects」で切り替え、既定は従来と同じ `Overlay`。 |
| Debug線の記録時点 | DX12/VulkanはFrameの準備時。OpenGLは `EndScene` の最後で、`EndScene` の外から登録した線はその場で描く。 |
| Buffer | OpenGLのUIはVertex/Index Bufferを再利用し、容量を超えた場合だけ必要量の1.5倍で作り直す。DX12は書き換えに対応せず、Vulkanは書き換え時にGPUの完了を待つため、毎Frame生成する。生成回数と容量は `GetBufferStatistics` と、計測値 `Renderer.UI.BufferCreations`、`Renderer.UI.BufferCapacityBytes`、`Renderer.DebugLine.UploadedBytes` で確認できる。 |
| 失敗時 | OpenGLでもUIとDebug線の準備か記録に失敗すると、DX12/Vulkanと同じくFrameを中断する。Shaderや記録先のFrameがない場合は、診断を1回出して描画だけを省く。 |

- **表示の変更点:** OpenGLの `SceneGame` で、Animation Debugの文字が画面右上に表示される。変更前の実行画像には表示されていなかった。Yキーで切り替えられる。
- **残る例外:** `FluidSurfaceRenderer` はRU12まで残す。`RHICommandList` の `Capture/RestoreOverlay*State` は、OpenGLの共通Scene命令が状態を復元するために使う。
- CPU回帰（Linux、clang 18）: Debug線の順序と深度の選択、準備失敗後に線を持ち越さないこと、画像の失敗時にその画像だけを省くこと、診断とUploadの回数、2倍FramebufferでのClip、Bufferの再利用・拡張・更新失敗を確認した。
- 変更前との画素比較（Mesa llvmpipe、OpenGL）: 図形、日本語、SVG、画像、回転とClipを含むUIは、Main Windowと補助Windowの両方で全画素が一致した。Editorの画面は色差が1以下だった。
- 同じ比較を8種のScene（`SceneGame`、Dam Break、Joule Heating、Thermal Contact、Astro Orbit、Charged Particle、Yee Wave、SoftBody Squeeze）でも行い、Dam Break以外は全画素が一致した。`SceneGame` はPhysics Debugの線をすべて表示し、Animation Debugを非表示にした条件で比べた。Dam Breakは処理時間を表示する文字の範囲だけに差があり、変更前同士の比較でも差が出る。
- GPU統合テスト（Mesa llvmpipe）: OpenGLで、UI後の状態復元、画像の失敗、Frame破棄と復帰、Debug線の深度、線を三角形に数えないこと、補助Windowの切り離しと復帰を確認した。OpenGLとVulkanのUIは、論理倍率1、1.25、2で既存の一致条件を満たした。Vulkanの描画と補助Windowの既存テストは、Validation Layerのエラー0件で成功した。
- 検証待ち: Windows B1/B2、C1/C4/C5全体、DX12の描画、実機GPUでのG4/G5、IME、異なるDPIのMonitor間の移動、性能差。

### RU11 — Application / Frame Lifecycle

**目的・依存:** RU01/RU08/RU09/RU10。ApplicationレベルのLegacy/Explicit分岐を統一Runtime契約へ移す。GraphicsとComputeのFrame進行を既存Frame同期と整合させる。

**主な対象ファイル:**
- `Core/Application.h/.cpp`, `Core/Window.h`、WindowManager関連（RU00で特定）
- `Renderer/RHI/IExplicitSceneRuntime.h/.cpp`, `RHIExplicitSceneRuntimeFactory.*`, `RHILegacyBackendFactory.*`, `RHIExplicitSceneSpecification.h`, `RHISceneFrameLifecycle.h`, `RHIFrameLifecycle.h`, `RHISceneMeshRenderer.*`
- `Platform/OpenGL/OpenGLContext.*`, `Platform/Windows/WindowsWindow.*`, `Platform/DirectX12/DX12SceneRuntime.*`, `DX12SceneContext.*`, `DX12FrameRenderer.*`, `Platform/Vulkan/VulkanSceneRuntime.*`, `VulkanSceneContext.*`, `VulkanFrameRenderer.*`
- `Core/Tests/ExplicitSceneFrameSelfTests.cpp`, `Core/Tests/README.md`, `Root/Root/main.cpp`

**実装指示**

- [x] RU11-01: 既存IExplicitSceneRuntime / RHISceneFrameLifecycleの拡張または責務・名前の整理によって、全Backend共通のScene Runtime contractを定義。Clear Demo用RHIFrameLifecycleとの違いを整理し、同じ役割を複製しない。
- [x] RU11-02: OpenGL Runtimeを既存OpenGLSceneFrameLifecycle/Graphics Adapterから構成。Window生成時にRuntime FactoryでBackendを決定し、Applicationの通常Frame loopからLegacy/Explicitの分岐を減らす。GPU Resourceの二重Device生成を防ぐ。
- [x] RU11-03: Update/CPU Queue/Prepare/Acquire/Record/End/Presentの所有者を1つずつ規定。Success/ResizeRequired/FatalErrorを維持し、Begin失敗時にDraw/End/Presentしない、End失敗時にPresentしない、Fatal後の同Context再利用禁止、準備済みSnapshot破棄。RendererとRuntimeの二重Finishを排除。
- [x] RU11-04: Scene切替・Offscreen capture・UI/Debug・Compute作業の記録位置を明示。Graphics Pass中のCompute recordを無条件に許容せず既存Compute Encoderの制約を尊重。
- [x] RU11-05: Main/Auxiliary WindowごとのFrame Slot/Swapchain/Context、共有Device/Queue、Viewport、Resize/Minimize/Restore、Closeを統一契約で扱う。現行のMain最小化時に補助更新も止まる等のUI仕様は、変更理由がない限り維持。
- [x] RU11-06: Shutdown順序を既存Core/Tests/README.mdに照合し、Scene/Renderer/Runtime/Window解放とGPU完了待機、外部Refが残るResourceの無効化、初期化途中失敗の冪等解放を検証。GPU完了が不明ならReadyを公開しない。
- [x] RU11-07: Runtime Factory/Legacy Factoryを共通入口へ集約する。旧Demoや独立Clear Demoの必要性を別扱いし、互換層の最終削除はRU13。

**検証:** B1/B2、C1/C2/C3/C4。CPU Mockで順序/count・Acquire/Submit/Present失敗・ResizeRequired/Fatal・再Init・Discard・Window Close. G1/G5/G7: 3 Backend通常起動、Scene切替、Main/補助WindowのResize/最小化/復帰/Close順、正常終了、Validation/Live Objects。失敗注入の実機再現が困難ならMock結果と区別して記録。

**完了条件:** 通常ApplicationはRuntime共通契約からFrameを進行し、同一Windowの成功FrameでBegin/Submit/Presentが各1回。失敗・Resize・Shutdown・補助Windowの既存動作維持。上位が使用するResourceのLifetimeが保証される。

**注意:** DX12/VulkanにOpenGL互換Commandを新設しない。GPU待ちを毎Frame強制する最適化退行を安易に採用しない。

#### RU11 実装契約・検証記録

| 段階 | 担当 | DX12 / Vulkan | OpenGL |
| --- | --- | --- | --- |
| 更新前の開始 | `ISceneRuntime::BeginUpdate` | 何もしない | Frameを開始し、Main WindowのContextを有効にする |
| Scene / Layer / UIの更新 | `Application::Run` | CPU Queueへ積む | 開始済みのFrameへ記録する |
| 準備 | `PrepareFrame` | Acquireより前にGPU Resourceを用意する | 破棄されていないFrameかを確認する |
| Acquire | `RHISceneFrameLifecycle::BeginFrame` | `CompleteSceneFrame` から1回呼ぶ | 更新前に開始済み |
| 残りの記録 | `DrawPreparedFrame` | Scene、Debug線、off-screen、UIの順 | なし |
| End / Present | `RHISceneMeshRenderer::FinishActiveFrame` | 1 Windowにつき1回 | 同左 |
| 補助Window | `RenderAuxiliaryUIWindow` | MainのPresent後 | 同左 |
| Event処理、Scene切替 | `Application::Run` | 補助Windowの描画後 | 同左 |

- **契約の名前:** `IExplicitSceneRuntime` を `ISceneRuntime` に、`RHIExplicitSceneRuntimeFactory` を `RHISceneRuntimeFactory` に変更した。`RHILegacyBackendFactory` は統合して削除した。`RHIFrameLifecycle` はClear Demo専用として残す。
- **OpenGL:** `OpenGLSceneRuntime` を追加した。Deviceの実体は `RenderCommand` が1つだけ保持し、このRuntimeが生成と解放を行う。`RenderCommand` 自体の整理はRU13の対象。
- **失敗:** 失敗したFrameは準備済みの参照を破棄する。ResizeRequiredは再生成して継続し、FatalErrorはApplicationを終了する。FatalError後のRuntimeはFrame開始を拒否する。補助Windowの記録に失敗した場合は、3 BackendともSubmitとPresentを行わず、そのWindowだけを閉じる。
- **Compute:** Encoderは `ISceneRuntime::CreateComputeCommandEncoder` から取得する。DX12は予約した処理をFrame開始時、描画Passの前に記録し、OpenGLはその場で実行する。Vulkanの通常Applicationは変更前と同じく未対応で、RU12で扱う。
- **終了:** 準備済みの参照、LayerとScene、補助Window、Renderer、Runtime、Main Windowの順に解放する。初期化の途中で失敗した場合もRuntimeをWindowより先に解放する。Compute結果は、GPUの完了を確認できない場合に完了扱いにしない（既存の `DX12SceneContext::Shutdown` の動作を維持）。
- **動作の変更点:** OpenGLの補助WindowはMainのPresent後に描き、Event処理はその後に行う。OpenGLの補助Windowは、Frameを開始できない場合も閉じる。補助WindowのUI計測値 `RendererAvailable` と `RendererMilliseconds` は、DX12/Vulkanと同じくOpenGLでも記録されない。計測区間 `Application.MainPresent` は、全BackendのWindowを対象とする `RHI.Present` に置き換えた。
- **削除:** `WindowManager` の補助Window描画（`RenderWindow` など）と、呼び出し元のないRuntimeの `DrawFrame` は、Frame進行が重複するため削除した。
- CPU回帰（Linux、clang 18）: Mock Runtimeで、更新中に記録する方式と更新後にAcquireする方式の両方について、順序と回数、Prepare・Acquire・Submit・Presentの失敗、Resizeの成功と失敗、初期化失敗時の解放順を確認した。
- OpenGL Runtimeの統合テスト（Mesa llvmpipe）: Frameと補助WindowのPresent回数、描画結果、最小化と復帰、補助Windowの失敗と再登録、FatalError後の拒否、二重Shutdown、再Initを確認した。
- `Application` の実行確認（Mesa llvmpipe、OpenGLとVulkan）: 補助Windowの生成・Resize・Close、MainのResize、最小化状態からの復帰、3回のScene切り替え、補助Windowを開いたままの終了を、同じProcessで2回ずつ行った。OpenGLのMain Windowは完了した94 FrameでPresentが94回だった。VulkanはValidation Layerのエラー0件だった。最小化は確認用Windowの状態で再現した。OpenGLの記録失敗による終了と、VulkanのShader読み込み失敗による初期化の中断も、異常終了せずに完了した。
- 変更前との画素比較（Mesa llvmpipe、OpenGL）: UI（Mainと補助Window）、Editor、8種のSceneのうち、Dam Break以外は全画素が一致した。Dam Breakは処理時間を表示する文字を含む。
- 検証待ち: Windows B1/B2、C1〜C4、DX12の描画、実機GPUでのG1/G5/G7、Windows上での最小化と復帰。

### RU12 — Compute連携 / Multi-pass Rendering

**目的・依存:** RU01/RU06/RU08/RU11。既存Compute基盤を保持し、Multi-pass GraphicsとGraphics/Compute間のResource利用契約を補う。具体的な検証対象は#622 Fluid Surface Renderer。既存CPU/GPU Solver（SPH、FFT、Sort、SDF等）の演算アルゴリズムは対象外。

**主な対象ファイル:**
- `Renderer/RHI/RHICompute.h`, `RHIExplicitComputeFrame.*`, `RHIDevice.h`, `RHITypes.h`, `RHIBuffer.h`, `RHITexture.h`, `RHIGraphicsPipelineSpecification.h`, `RHIOffscreenRenderTarget.*`, `RHISceneFrameLifecycle.h`
- `Renderer/Compute/GPUComputeResources.*`、その他既存Compute利用者（回帰・必要な最小移行）、`Platform/OpenGL/RHI/OpenGLCompute.*`, `Platform/DirectX12/DX12Compute.cpp`, `Platform/Vulkan/VulkanCompute.cpp`、各Backend Graphics/Target実装
- `Physics/Fluid/Debug/FluidSurfaceRenderer.h/.cpp`, `DamBreakScene.*`, `Physics/Tests/DamBreakSceneSelfTests.*`（実パスをRU00で照合）
- `Assets/Shaders/Vertex/FluidSurfaceParticle.vert`, `FluidSurfaceScreen.vert`, `Assets/Shaders/Fragment/FluidSurfaceDepth.frag`, `FluidSurfaceThickness.frag`, `FluidSurfaceSmooth.frag`, `FluidSurfaceComposite.frag`、必要に応じ既存Shaderビルド成果物
- `Renderer/RendererFrameDiagnostics.*`、関連Compute/Fluidテスト。

**実装指示**

- [x] RU12-01: RHIDevice::QueryComputeCapabilities/CreateComputeCommandEncoder、FrameWork、Completion、Readback、Barrierを調査。既存Graphics Queue/Compute Frame合流の実装を再利用。Capability（GL 4.3条件、Vulkan queue等）不足時は現行CPU fallback/Unavailableを維持。Graphicsの基本要件を上げない。
- [x] RU12-02: Graphics/Compute間のResource用途とアクセス、Producer/Consumer、記録位置、Resource range、GPU完了とCPU readbackを整理。Storage/GraphicsStorage/TextureSampling/Copy、Indirect命令の既存Consumer契約を確認。GL memory barrier、DX12 resource/UAV barrier、Vulkan stage/access/layoutをBackendで扱う。通常のPass内外制約を維持し、暗黙CPU同期による置換を避ける。
- [x] RU12-03: 水面描画が必要とする最小Texture Format（R32F、R16F）、Sampled + Color/Depth Attachment usageと対応Format、Read/Write状態を実装。Texture FormatとPipeline Attachment Formatの両方を一致。線形フィルタ・Nearest・クリア値・Format未対応時の処理をCapabilityで検証。汎用MRT/MSAAの追加は必要性と承認範囲に限る。
- [x] RU12-04: 複数Texture/Sampler Binding、Fullscreen Triangleの非Indexed Draw（RU06で必要分）、必要な粒子用頂点入力・Blend、GPU Timestampと結果の非同期取得を既存Graphics/Compute診断へ接続。GPU Queryを同期取得して毎Frame待つことを避け、未取得/失敗を0msとして記録しない。
- [x] RU12-05: FluidSurfaceRendererのPassを共通RHIで表現。粒子深度Pass、厚みPass、深度平滑化（ping-pong Target）、SceneのDepthと比較する合成Passの順序を保つ。各Passの入力/出力/clear/Depth/Blend/viewportを表にし、同一Textureの同時read/writeを明示的に避ける。ShaderのClip/Depth規則はBackend対応成果物で検証。
- [x] RU12-06: 既存OpenGL動作を最初の縦断Sliceで維持し、DX12/VulkanのShader/PSO/Pass接続を同じ契約で実装。未対応Capability・Target生成失敗時に空の水面として黙って成功せず、既存Particle表示等の明示Fallbackと診断を保つ。水面Rendererを切り離す際のGPU完了とResizeを検証。
- [x] RU12-07: DamBreakSceneの描画機能選択を `IsExplicitSceneMode()` から機能CapabilityとResource生成成功に変更。SimulationとRendererを分離し、CPU粒子Readback/Updateの追加負荷を計測する。CPU/GPU Solver設定や水面の利用可能性を別々に扱う。
- [x] RU12-08: SPH、GPU Sort/Scan/Reduction、FFT、SDF/Fieldと既存Compute検証の回帰を行い、Frame同期の変更が結果/Completion/Readbackへ影響しないことを記録。追加の汎用Bloom/Shadow/PostProcess/Render Graphは別ロードマップ候補。

**最小Pass契約（確定時に現行Shader・drawを精査）**

| Pass | 入力 | 出力 | 次の利用 |
|---|---|---|---|
| Particle depth | 粒子、View/Projection | R32F、深度Attachment | Smooth入力 |
| Thickness | 粒子 | R16F、既存加算合成規則 | Composite入力 |
| Smooth(n) | 前段R32F | 別R32F Target | 次のSmooth/Composite |
| Composite | 平滑Depth、Thickness、Scene Target/Depth | 現在のScene Color/Depth | 後続UI/Overlay |

**検証:** B1/B2、C1/C5、G6/G7。CPU: usage/format/binding不正、Pass依存とPing-pong、Completion失敗/遅延。GPU: 既知Compute結果のreadback、Compute→Graphics可視性、unsupported capability、各Passの参照画像/数値、空粒子、Resize、Target確保失敗、Texture上下面、Scene遮蔽・Alpha、複数View、時間取得未完了。3 Backend水面比較は同じ粒子Snapshot/Camera/解像度を使用。計測はウォームアップ後、同条件のCPU/GPU時間を比較。

**完了条件:** 既存Compute機能結果と同期を維持し、指定最小Multi-passが共通RHIで記録できる。3 Backendの対応環境で同等の水面表示・遮蔽・Depth/Thickness・合成が確認され、非対応環境は明示Fallback/診断。実機未確認を完了扱いしない。

**注意:** 既存FluidSurfaceRendererはOpenGL専用native stateを持つ。まず共通RHIによる等価な表示を目指し、物理モデルや見た目の再設計を行わない。Shader/Format/Draw不足により対象範囲を越える場合は停止して別承認を得る。

#### RU12 実装契約・検証記録

水面の1 Viewは次の順で記録する。途中の画像は、Viewと同じ縦横比で高さ540までとする。どのPassも、書き込み先と同じTextureを読まない。

| Pass | 入力 | 出力とClear | Depth / Blend | 描画 | 記録位置 |
| --- | --- | --- | --- | --- | --- |
| Particle depth | 視点座標の粒子（正方形4頂点とIndex） | R32F（0）、専用Depth（1） | Less、書き込みあり / なし | Indexed | Main描画先の前 |
| Thickness | 同上 | R16F（0） | なし / 全channel加算 | Indexed | 同上 |
| Smooth × 50 | 前段のR32F | もう一方のR32F（0） | なし / なし | 頂点Bufferなしの3頂点 | 同上 |
| Composite | 平滑化後のR32F、Thickness | Viewの色とDepth（Clearしない） | Less、書き込みあり / Source Alpha | 同上 | 物体の後、Debug線の前 |

| Resourceの受け渡し | 記録位置 | OpenGL | DX12 | Vulkan |
| --- | --- | --- | --- | --- |
| off-screen Color → 次のPassのSampling | Passの間 | Framebufferの切り替え | `RENDER_TARGET` と `PIXEL_SHADER_RESOURCE` の遷移 | Image LayoutとRender Passの依存 |
| Compute → Graphics | Frame開始時、描画Passの前 | `glMemoryBarrier` | ResourceとUAVのBarrier | Stage / Access / LayoutのBarrier |
| Compute → CPU | GPU完了後のPoll | Fence Sync | Fence | Fence |
| GPU時間 → CPU | GPU完了後のPoll | `GL_TIMESTAMP` | Timestamp Query | Timestamp Query |

- **共通契約:** `RHITextureFormat` と `RHIColorFormat` にR16FとR32Fを追加した。用途はoff-screen Targetだけで、R16Fは線形補間、R32Fは最近傍とする。`RHIGraphicsBindingLayout::ScreenPass` はTexture 2枚と20個の定数を渡す。`RHIBlendMode::Additive`、頂点Bufferを使わない `Draw`、off-screen Passをまとめる `BeginOffscreenSequence` / `EndOffscreenSequence`、GPU時間を待たずに取得する `MeasureGpuTime` を追加した。MRT、MSAA、Render Graphは追加していない。
- **対応の判定:** `RHIDevice::SupportsOffscreenRenderTarget` が、生成前に形式、寸法、加算合成と補間への対応を調べる。対応を宣言しないDeviceは拒否する。
- **View単位の処理:** `RHISceneEffect` はScene更新中に登録し、準備、off-screen Pass、合成の順にRendererが呼ぶ。Main、Scene View、Game Viewで同じ順序を使う。準備に失敗しても、残りの描画は続ける。
- **Fallback:** 水面の可否はBackend名ではなく、形式への対応と生成の結果で決める。失敗した場合は理由を1回出力し、次のFrameから粒子を表示する。Vキーで再び試す。
- **Compute:** Vulkanの通常Applicationでも `ISceneRuntime::CreateComputeCommandEncoder` を使える。予約と即時実行の区別は `RHIComputeCommandEncoder::RecordsImmediately` で判定する。既存のBarrier、Completion、Readbackの処理は変更していない。
- **GPU時間:** 未取得、失敗、対応しないQueueでは値を返さず、0 msとして表示しない。結果待ちは4回分までとし、超えるFrameでは計測しない。
- **表示の変更点:** 水面はPhysicsのDebug線より先に描く。粒子はPoint Spriteから正方形へ変えたため、中心が画面外にある粒子も欠けない。Viewと画素の縦横比が異なる場合も、粒子は投影どおりの形になる。水面を生成できない環境では、粒子へ切り替わるまでの1 Frameに水が表示されない。
- **あわせて直した不具合:** DX12/Vulkanの通常ApplicationがScene描画領域を設定しておらず、状態表示とPhysics Overlayの文字が出ていなかった。Frame開始時にWindowの寸法を、Editorの各Viewではその寸法を設定した。VulkanとDX12のCompute GPUテストは、Contextの初期化前にDeviceを生成していたため開始できなかった。生成順を直した。
- **残る例外:** `FluidSPHDemoLayer` のResident粒子描画と `RunGPUGridFluidDemo` はOpenGL専用のまま残す。扱いはRU13で決める。DX12/Vulkanの背景色は従来どおりRuntimeの設定を使い、Sceneの指定は反映しない。
- CPU回帰（Linux、clang 18）: 形式と契約の組み合わせ、Pipeline Cacheの区別、頂点数、処理の順序と統計、失敗時の破棄、空の粒子、形式未対応・Target・Buffer・Pipelineの生成失敗、再試行、寸法別のTargetの再利用を確認した。
- 移行前とのOpenGL画素比較（Mesa llvmpipe、1280×800、同じ粒子とCamera）: 差が1を超えたのは8画素で、最大差は75だった。大きな差は水面の縁の画素にある。状態表示の文字は処理時間を含むため除いた。Dam Break以外の9つの画面は全画素が一致した。
- OpenGLとVulkanの比較（Mesa llvmpipe）: Dam Breakは、背景と文字を除いて差が1を超えたのは9画素だった。GPUテストの2つの寸法では最大差が1だった。Resize、Editor、通常表示でValidation Layerのエラーは0件だった。
- Computeの回帰（Mesa llvmpipe、OpenGLとVulkan）: Dense/Sparse SDF、Scan、Reduction、Compaction、Radix Sort、Histogram、Uniform Grid、Indirect、Stochastic、FFT、Poissonを実行し、すべて成功した。`SceneGame` のSparse SDFはVulkanでも生成が完了した。
- CPU負荷（Linux、`-O2`、2744粒子、50回の中央値）: 登録時の複写と展開が0.06 ms、準備とBufferの生成が0.09 msだった。頂点の転送量は、1粒子あたり12 byteから80 byteに増えた。CPUのSolverが持つ粒子を直接読むため、GPUからの読み戻しは増えていない。
- DX12: C++は構文検査だけを行った。HLSLはglslangで構文を確認し、DXILはWindowsのMSBuildで生成する。
- 検証待ち: Windows B1/B2、C1/C5、DX12の描画、実機GPUでのG6/G7、平滑化50回のGPU時間。GPUテストの `--fluid-surface-parity` は、3 Backendの水面を同じ粒子で比較する。

### RU13 — Legacy互換層削除・最終検証

**目的・依存:** RU00〜RU12が完了し、すべての対象利用元が移行済みであること。最後に旧APIを撤去し、共通基盤の完成を確定する。

**主な対象ファイル/領域:** RU00台帳に登録した全残存caller、Material/Mesh/Buffer/Texture/Pipeline/RenderCommand/Renderer/RHIFactory/Runtime、UI/Editor/Debug/Demo、既存SelfTest、`structure.txt`, `Root/Root/` のプロジェクト設定/filters、関連ドキュメント。ファイル削除候補は先に利用元と役割を確認し個別承認。

**実装指示**

- [x] RU13-01: RU00と同じ検索を最新master+作業ブランチで実施し、移行元が0件（または意図的Platform限定Adapterのみ）である証拠を一覧化。include・ビルド設定・シリアライズ・サンプル・テスト・コメントも確認。
- [x] RU13-02: `SetRHITint/GetRHITint`, `SetRHITexture/GetRHITexture` 等のMaterial互換API、`HasLegacyPipeline`, `IsExplicitSceneMode/SetExplicitSceneMode`, `LegacyMeshResourceCreation`、旧生成/同期API、旧UI参照API、不要になったFactory/Bridgeを利用元移行後に撤去。単に同名型/関数があることを理由に削除しない。
- [x] RU13-03: Legacy RHICommandList / RenderCommand facade / VertexArray / Pipeline / Texture / Framebufferの残存責務を判断する。共通RHIの有用なAdapterやnative Backend内部の実装は残し、上位がLegacy/Explicitを選択する責務のみ除く。必要な独立Demo境界も明文化する。
- [x] RU13-04: C++規約・互換性・既存コメント・構成を整合させ、ファイル追加削除移動時はstructure.txtとvcxproj.filters/ビルド設定を更新する。旧ロードマップを上書きせず完了履歴・残るCapability制約へリンク。
- [ ] RU13-05: §6全項目の回帰。Debug/Release、CPU SelfTest、3 Backend・通常/比較Scene・Editor/複数Window・UI/Font/SVG・Dynamic Mesh・Masked/透明・水面/Compute・Validation・Shutdown。必要なら同一条件の30分長時間操作と性能/メモリ採取を実施。
- [ ] RU13-06: 最終的な対応機能表・例外/未実装範囲・実測性能・回帰結果・参照SHAを残し、レビューPRを提出。本書のマイルストーン状態を証拠と共に更新。終了後は自動で次計画へ進まない。

**検証:** B1/B2、C1〜C5、G1〜G8。検索差分とビルド構成整合、App/Runtime二重初期化・描画の有無、GPU resource leak/validation、Frame Time/作成・upload回数、同一Manifestと実描画比較。

**完了条件:** 通常Gameplay/Scene/Editor/UI/Physicsの上位APIからLegacy/Explicit選択責務がなくなり、対象3 Backendの共通RHI実機回帰が合格。旧互換APIの呼び出し元消滅と残すBackend境界の理由が明確。未検証・未対応機能は対応表に明記し、必須検証未完了なら完了にしない。

**注意:** native APIの検索結果0件が目標ではない。Platform層のnative実装は正当。独自Shader、特殊なDemo、明示Capability制約は残存Legacyと混同しない。

#### RU13 実装契約・検証記録

通常のSceneは3 Backendとも、同じScene、Material、Mesh、描画APIを使い、上位層は描画経路を選ばない。基準は master `d1ff85b`（RU12のマージ）。

**検索結果と判断（RU13-01）**

対象は `Root/Root/Raven`、`Root/Root/main.cpp`、`Root/Tests` のソース。「0件」はテストも含む。

| 対象 | 結果 | 理由 |
| --- | --- | --- |
| `SetRHITint` / `GetRHITint`、`SetRHITexture`、`Material::GetRHITexture` | 削除。前の3つは検索0件 | 色は `SetBaseColor`、Textureは `SetTexture` と `SetBaseColorTextureAsset` に統一した。 |
| `HasLegacyPipeline`、Materialの `Shader` とBind | 削除。0件 | Materialは値と描画Stateだけを持つ。Shaderは描画側が `ShadingModel` から選ぶ。 |
| `SetExplicitSceneMode` / `IsExplicitSceneMode` | 削除。0件 | 更新中に描くかどうかは、記録中のFrameの有無だけで決まる。 |
| `LegacyMeshResourceCreation`、`BuildLegacyResources`、`SyncGeometry` | 削除。0件 | GPU Bufferは `PrepareResources` がDeviceごとに作る。 |
| `VertexArray`、`VertexBuffer`、`IndexBuffer` とOpenGL版、`WindowManager` のWindow別VAO | 削除。0件 | 呼び出し元がない。頂点配列はOpenGLのCommandListが内部で持つ。`BufferLayout.h` はPipelineの頂点契約で使うため残す。 |
| `SandboxLayer`、`FlatColor.glsl`、`texture_test.vert` / `.frag` | 削除。0件 | 製品から生成していない。 |
| `EntityPicking.glsl`、`SelectionOutline.glsl` | `Fragment/` の2ファイルへ置き換え | 頂点Shaderは通常描画と同じ `test.vert` を使う。 |
| `UITextureView::GetLegacyTexture` | `GetTexture` へ改名 | Textureの抽象型を返すだけで、古い描画経路ではない。 |
| `RenderCommand`、`RHICommandList` | 残す | OpenGLのDevice、描画先、Context状態の保持だけに絞った。描画命令は持たない。参照元はRenderer、Texture、TextureAsset、OpenGLの実装。 |
| `Texture`、`OpenGLTexture`、`Framebuffer` | 残す | Textureは画像とFont Atlasの参照に使う。`Framebuffer` は互換APIとして残し、製品のScene描画では使わない。 |
| `OpenGLPipeline` | 残す | OpenGL Deviceの内部で、描画Stateを設定する。上位の `Pipeline` からは派生しない。 |
| `SetRHIRenderTargetTexture`、`GetRHIProperties`、`SyncRHIResources` | 残す | 共通経路の正規APIである。 |
| `FluidSPHDemoLayer` のResident粒子、`RunGPUGridFluidDemo` | 残す | GPUSPHとGPUGridFluidの計算ShaderはGLSLだけのため、OpenGL専用とする。前者は `Shader::Create` を使う。 |
| `--clear-*`、`--scene-*` の独立Demo | 残す | Backend単体の起動確認に使う。 |
| 診断ID `LegacyRHIInitializationFailed` | 残す | 記録済みの診断との互換を保つ。 |

ファイルの削除は合計21件である。計画時に承認された19件に、`Editor/EditorEntityPicking.cpp` と `Editor/EditorSelectionOutline.cpp` を加えた。この2件は旧Passの実装だけを持ち、移行後に中身がなくなるため、2026-12-28に個別の承認を得て削除した。

**描画の契約（RU13-02、RU13-03）**

| 項目 | 契約 |
| --- | --- |
| Editor View | 3 Backendとも、`BeginEditorViewportFrame`、Scene描画、`CaptureEditorViewportFrame` の順に呼ぶ。途中で抜けた場合は `DiscardEditorViewportFrame` で閉じ、描画先をWindowへ戻す。 |
| Outline / Picking | OpenGLも、Viewへ描いたDraw Itemをそのまま使う。Outline、Pickingの順に描く。Pickingは要求があるFrameだけ描く。Maskedの切り抜きは通常描画と同じ条件にする。 |
| 失敗時 | Shaderや記録の準備に失敗すると、理由を1回出力してFrameを破棄する。別の経路へは切り替えない。 |
| `BeginScene(camera)` の外のDraw | 登録しない。以前のOpenGLはその場で描いていた。 |

**動作の変更点**

- 独自Shaderまたは共通契約にないUniformを持つMaterialは、OpenGLでも描かない。エラーを出してFrameを破棄し、DX12/Vulkanと同じ結果になる。製品のMaterialに該当するものはない。
- OpenGLのPickingの対象は、ECSの全Entityから、そのViewへ実際に描いた物体へ変わった。
- OpenGLのPickingとOutlineも、off-screenの描画統計に含まれる。

**最終の対応表（RU13-06）**

「実装」はコードがあること、「確認」はこの環境で描画結果を確認したことを示す。OpenGLとVulkanの確認はソフトウェアGPU（Mesa llvmpipe）による。

| 機能 | OpenGL | DX12 | Vulkan |
| --- | --- | --- | --- |
| Buffer / Texture / Pipeline / Draw | 実装・確認 | 実装・未確認 | 実装・確認 |
| Unlit / Directional Lit、Opaque / Masked / Transparent | 実装・確認 | 実装・未確認 | 実装・確認 |
| Scene View / Game View、Picking、Outline | 実装・確認 | 実装・未確認 | 実装・確認 |
| Raven UI、Font、SVG、Debug線 | 実装・確認 | 実装・未確認 | 実装・確認 |
| 補助Window | 実装・確認 | 実装・未確認 | 実装・確認 |
| Compute | 実装・確認（GL 4.3以上） | 実装・未確認 | 実装・確認 |
| 水面のMulti-pass | 実装・確認 | 実装・未確認 | 実装・確認 |
| Resident粒子、GPUGridFluid Demo | 実装（OpenGL専用） | 非対応 | 非対応 |
| 独自ShaderのMaterial、MRT、MSAA | 非対応 | 非対応 | 非対応 |

**検証（RU13-05、Linux、clang 18）**

- CPU: Frame、描画順、統計、Material、Pipeline選択、Runtimeの失敗経路、Editor、Dam BreakのSelf Testが成功した。
- GPUテスト: OpenGL、Vulkan、Vulkanの補助Window、UIの比較、水面の比較が成功した。Validation Layerのエラーは0件。OpenGLには、OutlineとPicking、Maskedの切り抜き、Viewの中断、独自ShaderのMaterialでのFrame破棄を確認するテストを追加した。
- Compute: 12種をOpenGLとVulkanで実行し、24件とも成功した。
- 変更前とのOpenGL画素比較（1280×800）: 11画面のうち9画面は全画素が一致した。Dam Breakの2画面は、処理時間を表示する数字だけが異なる。
- Editor: 選択枠を表示したScene Viewは、FPSと処理時間の数字を除いて変更前と一致した。23回のPickingは、変更前、OpenGL、Vulkanで同じ結果だった。
- 補助Windowの生成と破棄、描画失敗後の終了、再初期化を行い、終了後に残るGPU Resourceは0件だった。
- DX12: C++の構文検査だけを行い、変更前と同じ結果だった。
- `UITextReflowTests` はこの環境では失敗する。変更前のmasterでも同じ3項目が失敗し、同じ箇所で異常終了する。原因は調べていない。
- 検証待ち: Windows B1/B2、C1〜C5、DX12の描画、実機GPUでのG1〜G8、実機の性能とメモリ、30分の長時間操作。このためRU13-05とRU13-06は未完了とする。

## 6. 共通検証マトリクス

以下は各RUの予定項目。既存入口の実行可否と引数は、その作業開始時点の `Root/Root/main.cpp`、テストREADME、build scriptを再確認する。assertベースCPU SelfTestはDebug構成で実施し、Releaseでassertが無効の場合は成功判定に代用しない。新しいテスト入口を必要に応じて追加するが、下記の存在が確認できた引数と混同しない。

### B: ビルド

| ID | 予定検証・入口 | 合否 |
|---|---|---|
| B1 | Windows Developer PowerShell: `./scripts/build-windows.ps1 -Configuration Debug -Platform x64` | 終了コード0、コンパイル/リンク成功、今回起因の警告/エラーなし |
| B2 | 同Release x64、GitHub Actions Windows Build | 終了コード0、両構成でBackendソースが含まれる。CIはGPU表示テストの代用にならない |

依存取得は既存 `scripts/bootstrap-windows-build.ps1 -InstallVulkanSdk` 等、既存CI手順に従う。準備済み環境では `-SkipBootstrap` を利用可。OutDir/実行ファイルの場所は現在のビルド設定から確認し固定の環境パスを仮定しない。

### C: CPU / Mock / 回帰（Root.exeの既存引数、UIは別ターゲット）

| ID | 予定検証・入口 | 主な確認 |
|---|---|---|
| C1 | `--test-explicit-frame` | Draw/Material/RHI/Frameの既存Mock、追加予定のDevice/Revision/Binding/Draw順序/失敗契約 |
| C2 | `--test-scene-runtime`, `--test-scene-view`, `--test-scene-transforms`, `--test-scene-lifecycle` | Scene更新・Snapshot・View/Camera/寿命 |
| C3 | `--test-editor-viewport`, `--test-editor-entity-commands`, `--test-editor-scene-lifetime` | Viewport座標、Picking、Entity世代、編集・Undo、Scene寿命 |
| C4 | 既存Raven UIテストターゲット（Root/Tests等、実構成をRU00で確定） | UV/原点、DPI、Clip、Image、Font、DrawList、Dock/Window |
| C5 | `--test-scene-simulation`, `--test-physics-collision`, `--test-softbody-integrated`, `--test-fluid-sph`, `--test-animation-runtime`, `--test-dam-break-demo` | Dynamic Mesh利用側・Physics/Animationの回帰。GPUが必要な入口はGPU試験として分離 |

例（Windows、Debug、リポジトリルートから既存出力を確認して実行）:

```powershell
msbuild Root/Root.sln /m /p:Configuration=Debug /p:Platform=x64
# OutDirとファイル名が一致する場合の例
& "./Root/Root/x64/Debug/Root.exe" --test-explicit-frame
if ($LASTEXITCODE -ne 0) { throw "Explicit Frame SelfTest failed" }
```

### G: GPU / 実機

| ID | シナリオ | 確認・合否 |
|---|---|---|
| G1 | 同一ビルドの通常起動 `--backend=opengl` / `--backend=dx12` / `--backend=vulkan` | 起動・通常描画・Scene切替・終了、エラーログなし |
| G2 | `--backend=<backend> --editor-backend-comparison` | 固定Manifest（5 Entity/4 Mesh等は現行docsに従う）、カメラ、色、Depth/Blend、透明分類、画角。実画像の一致は比較条件/許容差を記録 |
| G3 | Material/Meshの対象Scene | RGB/Alpha境界値、複数Entity/Material、Unlit/Lit/Masked/透明順、Dynamic頂点、Revision、glTF Texture |
| G4 | Raven UI / Debug | UI/Font/SVG/画像の原点、Aspect、Clip、Alpha合成、World/Screen Debug Depth、State復元、ライン統計 |
| G5 | Editor / 複数Window | Scene/Game View、Picking連続操作/Resize/Scene切替、Outline、Dock分離、異DPI、Resize/minimize/restore、補助Window Close復帰 |
| G6 | 対応GPU / Multi-pass | `--test-gpu-sph`, `--test-gpu-sph-render`, `--test-gpu-sdf-fluid`、既存Computeテスト群、`--dam-break-demo`。各起動モードの対応Backend/必要引数はmainとdocsで確認。GPU/CPU結果、Barrier、Readback、Depth/Thickness/Smooth/Composite、明示Fallback |
| G7 | Validation / Lifetime | OpenGL利用可能なDebug Callback/GL error、DX12 Debug Layer/Live Object、Vulkan Validation Layer。Resize、GPU完了、正常/失敗時終了、Resource解放。Device Removed強制再現等は実施可否を記録 |
| G8 | 性能・長時間 | [phase7-backend-comparison.md](../../docs/phase7-backend-comparison.md)の同一Scene/同一Release/同一条件で比較。Warmup後のFrame時間、DrawCalls、Index/Triangle、upload/作成回数、各View、メモリ、GPU時間、30分操作の実測。未計測値を0とせず性能順位を断定しない |

GPU試験では単にウィンドウが起動した、終了コードが0だったことだけを合格根拠にしない。色空間/Alpha合成/サンプリング/Clip/Depthの契約と差分、画像・readback・Validation・実操作など対応する観測方法を記録。同一比較条件でなければ参考扱いとする。固定Sceneの過去の検証済み範囲・未完了項目（正式Baseline、30分操作、高DPI等）は関連記録を参照する。

### 実施記録テンプレート

| 項目 | 記録 |
|---|---|
| RU ID / PR / Commit SHA | |
| 承認された範囲・対象ファイル | |
| Build B1/B2（構成、Toolset、Exit code） | |
| CPU C1〜C5（実行コマンド、成功/失敗件数） | |
| GPU G1〜G8（Backend、環境、操作、結果・画像/ログ） | |
| Capability/Unsupported とfallback | |
| 既存経路への回帰・性能計測 | |
| 未実施と理由・再確認条件 | |
| 差分の確認、structure.txt / filtersの整合 | |
| 残課題・完了判定・次の承認対象 | |

## 7. リスク管理と最終合格条件

| リスク | 予防・検証 | 主RU |
|---|---|---|
| Materialを共有して別Entityの色が変化 | Submit時点の確定値、Draw Parameter | RU02/RU07/RU09 |
| 別Device/世代のResourceを誤利用 | Native sharing domain、Generation、共通Cache | RU01/RU03/RU04 |
| GPU使用中にBuffer/Targetを破棄・変更 | Fence/Completion、Frame Slot保持、失敗時無効化 | RU01/RU04/RU08/RU11 |
| OpenGLのClip/State/色差 | 既存座標・合成規約、GPU画像/状態回帰 | RU05/RU06/RU10 |
| 透明・Maskedの描画やPicking差 | 共通Sort、Shader cutout、Depth/Blend、GPU Readback | RU07/RU08/RU09 |
| 補助WindowやResizeでstale Resource | Window別Context/Target/Sequence、共有Device識別 | RU01/RU08/RU11 |
| Computeの同期・結果退行 | 既存Encoder/Barrier/Completion、CPU/GPU回帰 | RU01/RU12 |
| 水面描画のPass間状態不整合 | Format/usage、Ping-pong、Barrier、明示capability | RU12 |
| 旧APIの早すぎる撤去 | Compatibility台帳、各RU移行後の検索・回帰 | RU13 |

最終完了は、次をすべて満たすこと。

- [ ] 3 Backendで同じ通常Scene / Material / Mesh / Asset / Draw APIから対象機能を描画できる。
- [ ] 上位層でBackendの違いを理由にLegacy/ExplicitのAPIを使い分けなくてよい。Capabilityによる機能選択は明文化されている。
- [ ] 同一Device内のリソース共有、Device再生成、Frame中/完了後の所有権と同期、終了順序が保証される。
- [ ] Opaque/Masked/Transparent、Unlit/Litの指定範囲、Static/Dynamic Geometry、Raven UI/Debug、Scene/Game View、Picking/Outline、複数Window、特殊描画の回帰確認が合格している。
- [ ] 既存Graphics/Compute連携のGPU回帰・Validationが合格し、明示されたCapability不足の扱いがテストされている。
- [ ] Debug/Release x64両構成が成功、既存機能のテスト結果および未対応の別計画が記録され、重大なValidationエラー/Resource寿命違反がない。
- [ ] 各RUのPR・検証結果・最終基準SHAが記録され、旧互換APIの利用元が消滅し、残すBackend内Adapterの理由が説明されている。

## 8. 改訂履歴

| 日付 | 内容 |
|---|---|
| 旧版 | Phase 0〜11によるLegacy/Explicit二重管理の解消計画。詳細はGit履歴。 |
| 2026-12-27 | #622までのmasterを静的監査。実装済みExplicit Offscreen/Picking/Outline/Auxiliary Window、Raven UI化、Computeを再利用する方針へ更新。RU00〜RU13に再編。Device/Lifetimeを前倒しし、共有Material/Draw Snapshot、透明ソート、Compute/Multi-pass水面、テストと承認ゲートを追加。最新HEADの実機検証は未実施。 |
| 2026-12-28 | RU13として互換APIと旧描画経路を撤去し、最終の対応表を5章のRU13記録に追加。Windows、DX12、実機の検証は未実施。 |
