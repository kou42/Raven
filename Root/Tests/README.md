# UI Reflow回帰テストの実行

`Root/Tests/UITextReflowTests.cpp` は通常のアプリケーションとは別の `main()` を持ちます。
既存の `Root/Root/Root.vcxproj` に `RavenUITest=true` を指定すると、通常の `main.cpp` を除外してテストをエントリーポイントに切り替えます。
UI Coreを含む既存エンジンのリンク設定を再利用するため、テスト専用に依存ライブラリを複製しません。

## Visual Studio Developer PowerShell / Developer Command Prompt

リポジトリのルートから実行してください。

```powershell
msbuild Root/Root.sln /m /p:Configuration=Debug /p:Platform=x64 /p:RavenUITest=true
& "./Root/Root/x64/Debug/RavenUITests.exe"
if ($LASTEXITCODE -ne 0) { throw "UI回帰テストが失敗しました (exit=$LASTEXITCODE)" }
```

実行ファイルの配置先はローカルのMSBuildプロパティや既存の `OutDir` 設定によって変わる場合があります。
その場合はビルドログの出力先にある `RavenUITests.exe` を実行してください。
成功時は終了コード0、期待値と実測値が異なる場合は標準エラーへ差分を出力して終了コード1を返します。

Releaseでも検証できます。

```powershell
msbuild Root/Root.sln /m /p:Configuration=Release /p:Platform=x64 /p:RavenUITest=true
```

通常アプリケーションへ戻すときは `/p:RavenUITest=true` を付けずにビルドします。
テストモードの中間生成物は `$(Platform)\$(Configuration)\UITests\` に分離されます。

**注意:** このモードは既存エンジン全体をビルドするため、通常ビルドと同じVisual Studio C++ツールセット、submodule、Vulkan SDKなどの依存関係が必要です。CIや実機での成功は未確認です。

## OpenGL実GPU Texture転送の統合テスト

`UIFontTextureGPUIntegrationTests.cpp` はGLFWの非表示WindowにOpenGL 3.3 Core Contextを作り、
GLAD初期化後に診断付きTexture生成・GPU readback・不正サイズ・既存GL errorの検出を確認します。
通常のUI Reflowテストとは別のエントリーポイントです。GPU/Displayが使える環境で実行してください。

```powershell
msbuild Root/Root.sln /m /p:Configuration=Debug /p:Platform=x64 /p:RavenUIGPUTest=true
& "./Root/Root/x64/Debug/RavenUIGPUTests.exe"
if ($LASTEXITCODE -ne 0) { throw "GPU Texture統合テストが失敗しました (exit=$LASTEXITCODE)" }
```

実行ファイルの配置先は既存の`OutDir`設定によって変わる場合があります。
共通Offscreen Target（描画の上下、Picking、Resize、GL状態の復元、失敗時にWindowへ描画しないこと）も同じ実行で確認します。
通常Sceneの共通Draw Item描画（従来経路との画素比較、透明順、off-screen View、統計、失敗後の復帰）も含みます。
Font Atlasの実GPU生成も検証する場合は`RAVEN_UI_TEST_FONT`に実在するTTF/TTCを指定してください。
未指定時はFont Atlas部分のみ明示的にスキップします。

```powershell
$env:RAVEN_UI_TEST_FONT = "C:/Windows/Fonts/arial.ttf"
& "./Root/Root/x64/Debug/RavenUIGPUTests.exe"
```

`RavenUITest=true`と`RavenUIGPUTest=true`は同時に指定しないでください。
GPU統合テストの中間生成物は`$(Platform)\\$(Configuration)\\UIGPUTests\\`へ分離されます。

### 水面描画の比較

水面の途中の画像、加算合成、GPU時間、契約に反する命令の拒否をOpenGLで確認し、
同じ粒子とCameraの水面をOpenGL、Vulkan、DX12で描いて画素を比較します。
`Root/Root`を作業Directoryにします。DX12には`Raven/Assets/Shaders/DirectX12/FluidSurface.*.dxil`が必要です（MSBuildが生成します）。

```powershell
& "../x64/Debug/RavenUIGPUTests.exe" --fluid-surface-parity
```

OpenGLだけを確認する場合は`--fluid-surface-opengl`を指定します。

## Phase 7: 性能記録Panelの回帰テスト

DX12補助WindowはGPUテスト実行ファイルを`--dx12-auxiliary`で起動して検証します。
`Root/Root`を作業Directoryにし、Scene/UIのDXIL ShaderとDX12対応GPUが必要です。

```powershell
& "../x64/Debug/RavenUIGPUTests.exe" --dx12-auxiliary
```

ビルドは上記の`RavenUIGPUTest=true`を使用します（実際のOutDirに合わせてPathを調整）。
このモードはOpenGLを初期化せず、実OS Windowを表示します。共有Deviceの同一性、
Main Context終了後の共有Device生存、補助SwapChainの描画・Resize・3回の解放、
重複登録拒否、終了後の描画拒否、Runtime Shutdown時の補助解放を確認します。
DX12のpixel readbackは含みません。実EditorのScene/Game Texture表示と入力操作は別途実機で確認します。
Debug実行ではログのDX12 Debug Layer Warning/Errorも確認してください。

Vulkanは同じGPUテスト実行ファイルに`--vulkan-auxiliary`を指定します。
`Root/Root`を作業Directoryにし、Vulkan Loader/対応GPUとScene/UIのSPIR-Vが必要です。

```powershell
$env:RAVEN_RHI_VALIDATION = "1"
& "../x64/Debug/RavenUIGPUTests.exe" --vulkan-auxiliary
```

Main/補助のDevice・Queue同一性、Main Context終了後の共有Instance生存、Mainが書く
Viewport Textureを補助2 WindowでSamplingする経路、3回のClose、補助Resize、
Main RenderPass/Texture交換後のDescriptor再準備を検証します。
GPU pixel readbackは含みません。DebugではValidation Layerが利用可能であることと、
ログにWarning/Errorがないことも確認してください。
再生成待ちは`ResizeRequired`として再試行し、完成Frameの件数へ計上せず、Closeしません。

`TestEditorDetachedLayoutSave`は実DockからScene/Game/Inspectorを抽出し、保存用Snapshotの
順序・選択・非表示Panel・重複防止、元Pane消失時の既定Pane/先頭Paneへの復元を確認します。
一時ファイルへの保存・読み込みとDock再生成、不正入力時の出力維持も検証します。
実行中のDockと切り離しContentの所有権が変化しないことを確認し、OS補助WindowやGPUは生成しません。

`TestStatisticsRecordingPanelLifecycle`は、開始・停止・保存ボタンを実際のKeyboard入力経路で操作し、
非表示中のSnapshot集計、別UIContextへのContent移譲・元Contextへの復帰、CSV内容、
Detach後の記録リセットを確認します。保存先はテストごとの一時ディレクトリへ隔離します。
このテストはGPU・Font・OS補助Windowを生成しません。

`TestWindowUIKeyRouting`はApplicationの共通キー配送をGPU/Window生成なしで通し、
補助ContextのClipboard、共有履歴、前面Layer優先と処理済み入力の配送停止、
Text/Popup/Mouse Capture/Drag/Gizmo/Repeat/Key Releaseの拒否を検証します。
MainのFocusを補助Contextの操作へ流用しないことも確認します。

Windowsでは末尾の`TestWindowsMouseMessageCoordinates`がNo-APIのOS Windowを一つ生成します。
OpenGL Context・SwapChain・GPUは使用せず、Windowは直ちに非表示にします。
実際のWndProc/GLFW callbackへqueue済みDown/Move/Upと縦横Wheelを配送し、
現在のCursor位置に依存しない座標保持、Screen→Client変換、負のClient座標を検証します。
このWindows固有テストにはOS Windowを生成できる環境が必要です。

`TestInputProviderLifetime`はMain相当の最初の生存providerを保持し、中間/先頭/末尾の
任意順破棄、補助providerの反復Close、最後の破棄後のNeutral値をGPUなしで確認します。
`TestDetachedInspectorViewport`は実InspectorのDock抽出・別Context移譲・Resize・復帰と、
Window論理座標のRoot/Page寸法および空でないClipを確認します。
`TestInspectorCommitHistoryRouting`には移譲後の不完全入力/PreviewをSnapshot同期で壊さず、
Enter/Focus喪失が一度だけCommandを確定し、移動先/復帰先でUndo/Redoできる回帰も含みます。

GPU統合の`TestDetachedUIRendering`は共有OpenGL Contextを3回生成・破棄し、
Stretch/Clip付きDock本文を移譲してpixel readbackで可視描画を確認します。
補助WindowのResizeと元Dock復帰後も採取し、GL errorなし・Core ProfileのPolygon Mode復元を確認します。
default framebufferを検証するため小さいテストWindowを表示します。実GPUとOS Displayが必要です。

Windows Build CIではDebugとReleaseそれぞれで通常ビルドとこのCPUテスト全体を実行します。
ログは`windows-debug-x64-logs` / `windows-release-x64-logs`へ成否にかかわらず保存します。
実機でのTab切り離し・Close復帰と、Backend/DPI別Baseline採取は`CODEX_CLOUD.md`の手順で別途確認します。

## Vulkan Entity Pickingの独立GPU統合テスト

`VulkanEntityPickingGPUIntegrationTests.cpp`はSwapChain・表示Windowを作らず、実Vulkan Driverを使います。
通常アプリやOpenGL GPUテストとは別の`main()`を持ち、Visual Studioプロジェクトでは非コンパイル項目として登録しています。

確認内容:

- Game ViewがPicking Pass・Readback Slotなしで生成できることと、Picking生成失敗時のResource回収。
- R32_SINT背景値`-1`、通常Color PassのDepthをLOADした遮蔽、TopLeftの非対称Pixel位置。
- 重なったGeometryの最前面EntityIndex、完了前の非公開、2 Frame SlotのReadback、古いSequence破棄。
- MaskedのCutoffとTint Alphaによる透明部分の除外、Material定数の予約件数超過の拒否。
- Resizeに相当するTarget再生成時の未消費結果リセットと、Validation Errorが0件であること。

WindowsではVulkan SDKとVisual Studio Developer PowerShellを使用し、リポジトリルートで次を実行します。
通常アプリのMSBuildでもShaderは生成されますが、この独立テストでは必要な4 Shaderだけを明示的に生成します。

```powershell
$repo = (Resolve-Path .).Path
$testOutput = Join-Path $repo "artifacts/vulkan-picking"
New-Item -ItemType Directory -Force -Path $testOutput | Out-Null
& "$env:VULKAN_SDK/Bin/glslc.exe" Root/Root/Raven/Assets/Shaders/Vulkan/SceneTriangle.vert -o Root/Root/Raven/Assets/Shaders/Vulkan/SceneTriangle.vert.spv
if ($LASTEXITCODE -ne 0) { throw "Vertex Shader compile failed" }
& "$env:VULKAN_SDK/Bin/glslc.exe" Root/Root/Raven/Assets/Shaders/Vulkan/EntityPicking.frag -o Root/Root/Raven/Assets/Shaders/Vulkan/EntityPicking.frag.spv
if ($LASTEXITCODE -ne 0) { throw "Picking Shader compile failed" }
foreach ($name in @("SceneMaterial.vert", "SceneMaterialPicking.frag")) {
    & "$env:VULKAN_SDK/Bin/glslc.exe" "Root/Root/Raven/Assets/Shaders/Vulkan/$name" -o "Root/Root/Raven/Assets/Shaders/Vulkan/$name.spv"
    if ($LASTEXITCODE -ne 0) { throw "$name compile failed" }
}
$sources = @(
    "Root/Tests/VulkanEntityPickingGPUIntegrationTests.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanDevice.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanPhysicalDevice.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanGraphicsPipeline.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanMaterialConstantBuffer.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanOffscreenRenderTarget.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanSceneRenderTarget.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanSceneRHITexture.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanSceneTexture.cpp",
    "Root/Root/Raven/Platform/Vulkan/VulkanSceneBuffer.cpp",
    "Root/Root/Raven/Renderer/RHI/RHIMaterialProperties.cpp",
    "Root/Root/Raven/Renderer/RHI/RHIOffscreenRenderTarget.cpp"
)
& cl.exe /nologo /std:c++17 /EHsc /DGLFW_INCLUDE_NONE `
    "/I$repo/Root/Root" "/I$repo/Root/Root/include" "/I$env:VULKAN_SDK/Include" `
    "/Fo$testOutput/" "/Fe$testOutput/VulkanPickingTests.exe" $sources `
    /link "/LIBPATH:$env:VULKAN_SDK/Lib" vulkan-1.lib
if ($LASTEXITCODE -ne 0) { throw "Vulkan Picking test build failed" }
# SDKをcopy-only配置している場合もValidation Layerを見つけられるようにします。
$env:VK_LAYER_PATH = "$env:VULKAN_SDK/Bin"
$env:RAVEN_VULKAN_REQUIRE_VALIDATION = "1"
$env:VK_LAYER_ENABLES = "VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT"
Push-Location "$repo/Root/Root"
try {
    & "$testOutput/VulkanPickingTests.exe"
    if ($LASTEXITCODE -ne 0) { throw "Vulkan Picking GPU integration failed" }
} finally {
    Pop-Location
}
```

Linuxでの確認はMesa llvmpipeとKhronos Validation Layer（同期検証有効）で成功しました。
GCCでは既存Base.hの無効コード内の矢印文字を除いた一時ヘッダーと、既存型/メンバー同名宣言用の
`-fpermissive`を使用しています。Windowsの正式ビルド・Editor実操作は別途必要です。
この独立テストは既存Windows GPU workflowからは自動実行されません。

## Phase 7: 複数WindowとC++ Allocation計測

Vulkan SDR出力の追加検証（先に `test-windows-gpu.ps1` で同構成のGPUテストをビルド）:

```powershell
Push-Location Root/Root
../x64/Debug/RavenUIGPUTests.exe --vulkan-surface-formats
../x64/Debug/RavenUIGPUTests.exe --vulkan-color
Pop-Location
```

`--vulkan-color` はMaterialの基準画像（Unlit Masked、Directional Lit、Lit Masked）も描画し、Resize前後の画素を比較します。
同じ基準画像はOpenGLの通常GPUテスト（引数なし）でも比較します。DX12の画素比較は未実装です。

`--vulkan-surface-formats` はWindow不要のCPU形式選択・transfer clear変換検証。
`--vulkan-color` はCPU検証に加え、Main UNORMと補助Windowの強制SRGB Surface/UNORM View、
Resize後のclear/opaque/半透明Blend/Viewport画像をGPU readbackし、各channelの誤差2/255以内を確認する。
同一Deviceのmutable swapchain拡張と依存拡張、BGRA SRGB Surface、TRANSFER_SRC対応が必要で、
条件不足をskip成功にはしない。通常表示ではUNORMがあればmutableは不要で、readbackも必須ではない。
Debug/Release双方で実施する。Vulkanの数値色検証であり、DX12/OpenGLの数値色readbackは追加していない。

`UIPerformanceTests.cpp`をCPU UIテストへ追加しました。完了Windowの集計、独立したContext/Applicationの
Frame連番、重複排除、最小化/Close後の古い値の除外、CloseしたWindowの履歴保持、Window IDの追加、
Window別履歴の上限、項目別の未計測値、CSVのScope・サンプル数・N/A、再開始を検証します。
通常モードとAllocation計測モードの両方で、入れ子・例外・Thread分離、Aligned / Sized / Nothrow / 0 byte、
new_handler失敗、およびSTL一時領域の確保を検証します。

通常のDebug/Releaseテストは従来どおりです。Allocation計測を有効にする場合:

```powershell
./scripts/test-windows-ui.ps1 -Configuration Debug -Platform x64 -AllocationProfiling
./scripts/build-windows.ps1 -Configuration Release -Platform x64 -AllocationProfiling
```

MSBuildを直接使う場合は`/p:RavenUIAllocationProfiling=true`です。計測用の中間生成物と実行ファイルは
`AllocationProfile`配下へ分離します。通常ビルドはGlobal new/deleteを置換しません。
Windows CIの`UI allocation profiling x64`ジョブでも、計測モードのCPU UIテストを実行します。
このジョブとWindows/MSVCでの実行結果は、結果が得られるまで未確認です。

Linuxで同じテストを独立実行する場合は、`RAVEN_UI_PERFORMANCE_TEST_MAIN`を定義し、
`UIPerformanceTests.cpp`、`AllocationMeasurement.cpp`、`StatisticsActions.cpp`、`StatisticsUISnapshot.cpp`、
`CPUProfiler.cpp`をリンクします。計測モードには`RAVEN_ENABLE_ALLOCATION_MEASUREMENT=1`を追加します。
Threadを使用するため`-pthread`が必要です。既存Base.hの無効コード内の矢印文字はGCC向けの一時ヘッダーで
除いて確認しており、これをWindows正式ビルドの合格とは扱いません。

## Scene Graph SG0のCPU回帰テスト

`SceneStorageTests.cpp` はScene/Window/GPUに依存せず、Sparse Setのswap-and-pop、
Index再追加、Clear、mutable/const Iterator、move-only所有型、構築失敗と移動代入失敗時の
索引整合性を検証する独立実行ファイルです。Rootの通常実行ファイルにはリンクしません。
`assert`を使用するため`NDEBUG`を定義しないでください。

```sh
g++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -I Root/Root Root/Tests/SceneStorageTests.cpp -o /tmp/raven-scene-storage-tests
ASAN_OPTIONS=detect_leaks=0 /tmp/raven-scene-storage-tests
```

上記のLeakSanitizer無効化はptrace下のクラウド環境用です。Leak検証を実施したとは扱いません。
Visual Studio Developer Command Promptでは、リポジトリルートから以下で単独実行できます。

```bat
cl /nologo /std:c++17 /EHsc /W4 /I Root/Root Root/Tests/SceneStorageTests.cpp /Fe:%TEMP%\raven-scene-storage-tests.exe /Fo:%TEMP%\raven-scene-storage-tests.obj
%TEMP%\raven-scene-storage-tests.exe
```

`SceneLifecycleSelfTests.cpp` のSG0ケースは別Sceneの同一Handle拒否、二重破棄、古いEntityの
Component操作拒否、破棄Queue後のIndex再利用、親破棄時のDetach、無効Index、
View走査中の値変更と遅延破棄を確認します。既存のDebug専用入口から実行します。

```powershell
./scripts/build-windows.ps1 -Configuration Debug -Platform x64
& "./Root/x64/Debug/Root.exe" --test-scene-lifecycle
if ($LASTEXITCODE -ne 0) { throw "Scene lifecycle test failed" }
./scripts/build-windows.ps1 -Configuration Release -Platform x64
```

Scene LifecycleテストはEngineのWindowsリンク依存を必要とします。
LinuxのStorage単体テストやGCC構文確認は、このWindowsビルド・実行の代替合格とはしません。
Scene所有権と無効化の契約、未検証事項はルートの`RAVEN_SCENE_GRAPH_SG0.md`を参照してください。

SG0のStorage単体テストとDebug Scene Lifecycleをまとめて検証する場合:

```powershell
./scripts/test-windows-scene.ps1
```

既にDebugアプリをビルド済みの場合は`-SkipBuild`、依存関係を設定済みの場合は
`-SkipBootstrap`を指定できます。独立Storageテストは毎回MSVCでコンパイルし、
`/UNDEBUG`でassertを有効にします。結果とコンパイルログは`artifacts/logs/windows-scene-*.log`へ保存します。
Windows Build CIのDebugジョブでも両テストを実行し、既存のログArtifactに結果を含めます。
Releaseジョブは従来のEngineビルドを継続します。Scene Lifecycleの専用入口はDebug限定です。

## Scene Graph SG1

`./scripts/test-windows-scene.ps1`はSG0に加えて`--test-scene-graph`と
`--test-editor-entity-commands`を実行し、親子走査・破棄・Undo/Redo・Snapshot・World-space互換性を検証します。
単独で実行する場合はDebugアプリに各引数を指定してください。

`--measure-scene-graph`はDebug/Release双方でGPU/Windowを作らず、
wide/chain各1024 Entityを3回走査します。各Nodeで全Relationshipを再走査する方式と、
呼び出し内で子リンクを作る方式の構築込み時間・訪問数を出力します。
時間閾値は合否に使いません。Windows CIが両構成の計測ログを保存します。
契約と制約は`RAVEN_SCENE_GRAPH_SG1.md`を参照してください。

## Scene Graph SG2

`./scripts/test-windows-scene.ps1`で独立TRS数値テストと`--test-scene-transforms`を実行し、
Local/World、Dirty、親変更、Shear拒否、破棄・世代再利用、Camera、Editor履歴を検証します。
独立数値テストはLinuxでもGPU/Windowなしで実行できます。

```sh
g++ -std=c++23 -Wall -Wextra -Werror -g -fsanitize=address,undefined -I Root/Root \
  Root/Tests/TransformMathTests.cpp Root/Root/Raven/Math/TransformMath.cpp \
  -o /tmp/raven-transform-math-tests
ASAN_OPTIONS=detect_leaks=0 /tmp/raven-transform-math-tests
```

既存EntityはWorld-spaceのままです。Localを使用する場合はSceneのEnable/SetLocal/SetWorld APIを使います。
規約、失敗時の扱い、SG3まで未対応の組合せは`RAVEN_SCENE_GRAPH_SG2.md`を参照してください。

## UI Modernization M0 Baseline

`RavenUITest=true`の回帰テストに`TestUIModernizationBaseline`を含みます。
100/1,000/10,000個のUIPanelについて静的・毎Frameサイズ/色更新・Scrollの9ケースを実行し、
`baseline,`で始まるCSV行を標準出力へ出します。条件・区間・結果は
[UI Modernization Baseline](../../docs/UI_MODERNIZATION_M0_BASELINE.md)を参照してください。
時間の固定閾値は設けず、描画量と実Geometryの一致・計測区間の整合性を回帰条件とします。


M1の`TestUIDirtyInvalidation`も同じUI回帰テストで実行します。
Dirty伝播、同値更新60 FrameのMeasure回数、Text/Opacity/Transform/Clip/Theme/DPIの
実DrawCommand検証については[M1設計・結果](../../docs/UI_MODERNIZATION_M1_DIRTY.md)を参照してください。


## UI Modernization M2: DrawList Cache

同じRavenUITest=trueでCache有無のCommand比較、親Transform/Clip/Theme/DPI/移譲、
Popup/Tooltip/Overlay、未監査型・Resourceのfallbackと寿命、保持容量・解放を検証します。
`cache_baseline,`行は100/1,000/10,000 Widgetの静的/動的/90:10混在×Cache off/onを記録します。
GPU統合はCache off/onを別々に通し、Hit Counterを確認してからPixel readbackします。
設計、条件、再実行と測定結果は[M2 Cache](../../docs/UI_MODERNIZATION_M2_CACHE.md)を参照してください。


## UI Modernization M3: Inspector Controller / Pull

同じRavenUITest=trueで比較同期、1更新1Pull、未確定入力/外部更新、主要数値欄の実Callback、
Undo/Redo、Window移譲、複数選択拒否、Entity破棄、同一Sceneアドレス/Handle再利用、Controller再接続を検証します。
EditorLayerの既存Scene寿命回帰も実行します。既存InspectorSnapshot自己テストはassert内のAttachを含むためDebugのみ実行し、
新M3回帰はCheckを使いReleaseでも検証します。
設計・Lifetime・結果・未検証事項は[M3 Inspector](../../docs/UI_MODERNIZATION_M3_INSPECTOR.md)を参照してください。

## 独立数学CPUテスト

Visual Studio C++ x64 ツールセットを使用します。GPU・Vulkan SDK・Engine のリンクは不要です。

```powershell
./scripts/test-windows-math.ps1 -Configuration Debug
./scripts/test-windows-math.ps1 -Configuration Release
```

MathConstants の型・定数評価・参照値・既存 API 互換性・Infinity/NaN を検証します。Release でも失敗時は非ゼロ終了します。ログは `artifacts/math/<Configuration>/` に出力します。

Phase 02: 同じ数学テストスクリプトで MathScalarTests も実行します。符号付き整数の最小値、NaN、符号付きゼロ、定義域、Hypot の中間 overflow/underflow 回避、Fma を検証します。

Stage 1: MathStage1Tests を追加。周期境界、無効周期、絶対/相対誤差、ULP、補償和、整数除算・overflow、Morton round-trip を検証します。MSVC Debug/Release 実行は未確認です。

Stage 2: MathStage2Tests を追加。三角関数、指数対数、角度境界、補間、時間分割による減衰の整合性、30種類のイージング端点を検証します。MSVC 実行は未確認です。

Stage 4: MathStage4Tests と MathStage4LinearAlgebraTests を追加。数値微分・複合積分公式の観測収束次数、Gauss-Legendre の多項式厳密性、局所適応 Simpson・大域適応 Gauss-Kronrod・Romberg・広義積分の収束と評価上限、逆向き区間、三次・四次方程式の重根、各求根法の非収束、LU/Cholesky/LDLT/QR/最小二乗/固有値/SVD/擬似逆行列/反復法の残差と失敗条件を検証します。Linux の g++ 13 / clang++ で C++23 ビルド・実行を確認済み、MSVC 実行は未確認です。

Stage 5: MathStage5Tests を追加。数値勾配・偏微分・方向微分の解析解比較と収束次数、Jacobian の成分順、Hessian の厳密対称性、発散・回転の向き、線積分・面積分（外向き流束）・体積分、前進モード（Dual・Nested Dual・Hyper-Dual）と逆モード（Tape の再利用・勾配蓄積・無効ハンドル）の微分を検証します。Linux の g++ 13 / clang++ で C++23 ビルド・実行を確認済み、MSVC 実行は未確認です。

Stage 6: MathStage6Tests を追加。陽解法（Euler/中点/Heun/RK4）と陰解法（陰的 Euler/陰的中点）の観測収束次数、硬い方程式での陽解法の発散と陰解法の安定性、シンプレクティック解法（半陰的 Euler/Verlet/速度 Verlet/Leapfrog）のエネルギー誤差の有界性と陽的 Euler のドリフト、RK45・Dormand-Prince の埋め込み誤差推定の次数・適応刻みの精度・逆向き積分・棄却・刻み下限・ステップ上限、直線探索（Armijo/強 Wolfe）の条件、黄金分割・Brent 最小化、最急降下・Newton（不定値 Hessian の修正）・BFGS・L-BFGS・射影勾配・Gauss-Newton・Levenberg-Marquardt・Nelder-Mead の収束と非収束、連立 Newton 法の特異 Jacobian、拘束射影の線形従属拘束、KKT 系と Lagrange 乗数の符号規約、非線形最小二乗フィットを検証します。Linux の g++ 13 / clang++ で C++23 ビルド・実行を確認済み、MSVC 実行は未確認です。

Stage 7: MathStage7Tests を追加。PCG32 の参照出力（pcg-c の check-pcg32、seed 42 / stream 54）との一致、PCG32 の Advance、xoshiro256** の Jump（GF(2) 行列の 2^128 乗で別途計算した状態との一致）、Seed による再現性、一様・正規・指数・ベルヌーイ・二項・ポアソン分布の平均・分散と確率質量、Alias Method と線形 CDF の頻度、Shuffle の順列の一様性、円板・球面・半球・cos 重み付き半球・三角形サンプリングの分布と PDF の正規化、Halton / Hammersley / Sobol（scipy.stats.qmc.Sobol との一致と1次元射影の層別性）、Poisson Disk の最小距離、Jittered の層、モンテカルロ積分の標準誤差と重点サンプリング、Perlin / Simplex / Value / Worley ノイズの値域・連続性・Seed・解析勾配、Worley の総当たりとの一致、fBm 等の値域、周期ノイズの周期性、Curl ノイズの発散 0、補償加算、母集団・標本の分散、numpy と同じ分位数、Welford の結合、移動平均・EMA、単回帰・多項式回帰、numpy と同じ畳み込み・相互相関、FFT と DFT の一致・往復・Parseval、ローパス・ハイパス・ガウスフィルタ、sRGB 変換、トーンマッピング、Fresnel・Schlick、GGX・Beckmann の正規化、深度規約の往復、UNorm/SNorm、全半精度値の往復と丸め（コンパイラが _Float16 を持つ場合はその変換とも比較）、球面座標、Legendre 多項式の直交性、実球面調和関数の正規直交性を検証します。確率的な検査は固定 Seed のため決定的です。Linux の g++ 13（ASan/UBSan 付きを含む）/ clang++ 18 で C++23 ビルド・実行を確認済み、MSVC 実行は未確認です。

Computational Geometry Stage 0（CG01–CG03）: 同じ数学テストスクリプトで GeometryTopologyTests と GeometryTopologyBenchmarks（benchmarks.log）も実行します。Raven/Geometry/Core と Raven/Geometry/Topology の .cpp を一緒にコンパイルします。型付き Index、失敗契約、点群の正規化（非有限値・重複点・入力順序）、Half-Edge の構築と破損配列の検出、Quad-Edge の代数的恒等式と削除後の参照、相互変換、位相分類（閉曲面・円板・穴・メビウスの帯・非多様体・破損接続）、自己交差候補と総当たりの一致を検証します。Linux の g++ 13（ASan/UBSan 付きを含む）/ clang++ 18 で C++23 ビルド・実行を確認済み、MSVC 実行は未確認です。

Computational Geometry Stage 1（CG04–CG06）: 同じ数学テストスクリプトで GeometryConvexHullTests と GeometryConvexHullBenchmarks（benchmarks.log）も実行します。Raven/Geometry/Core・Topology の .cpp と Raven/Math/Precision/RobustPredicate.cpp を一緒にコンパイルします。2D 凸包（角のみ・境界の共線点を含む場合、低次元、1 ULP 刻みのほぼ退化した入力、総当たりとの一致、入力順序の不変性）、3D 凸包（格子・共面・共線・球面・クラスタ、全点の内包、閉多様体・外向き・Euler 標数 2、総当たりとの一致）、半平面・凸多角形クリッピング（頂点通過・接触・辺一致、面積保存）、凸多面体の平面切断（cap 生成、頂点・辺・面との接触、体積保存、連続切断、面と頂点の出所）を検証します。Linux の g++ 13（ASan/UBSan 付きを含む）/ clang++ 18 で C++23 ビルド・実行を確認済み、MSVC 実行は未確認です。

Computational Geometry Stage 2（CG07–CG11）: 同じ数学テストスクリプトで GeometryDelaunayTests と GeometryDelaunayBenchmarks（benchmarks.log）も実行します。Raven/Geometry/Core、Topology、Delaunay の .cpp と Math/Precision/RobustPredicate.cpp を一緒にリンクします。三角形接続（ゴースト三角形・キャビティ・flip・Quad-Edge 変換）、Bowyer–Watson と Lawson flip の挿入（5 種類の分布 × 2 方式 × 3 種類の挿入順序、格子、極端な座標、重複・非有限値）、制約辺の保持、分割統治法、削除・移動と全再構築の比較を、全頂点との総当たりの空円検査と三角形数（2n − h − 2）で検証します。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行です。

Computational Geometry Stage 3（CG12–CG15）: 同じ数学テストスクリプトで GeometryVoronoiTests と GeometryVoronoiBenchmarks（benchmarks.log）も実行します。Raven/Geometry/Core、Topology、Delaunay、Voronoi の .cpp と Math/Precision/RobustPredicate.cpp を一緒にリンクします。Delaunay の双対（双対隣接と Delaunay 辺の一致、辺の端点の等距離性、半直線の向き、共円三角形の頂点統合、共線・単一点・空・削除済み site）、有界セル（総当たりの参照実装との一致、面積和、最近傍条件、空セル、不正な領域の拒否）、Fortune（一般位置・格子・共円・同じ y の行・共線・クラスタで CG13 のセルとの一致、重複 site、非有限値）、問い合わせ（最近傍と総当たりの一致・同距離の扱い、Sibson 座標による定数・一次関数の再現、凸包外・凸包の辺上の拒否）を検証します。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行です。

Computational Geometry Stage 4（CG16–CG18）: 同じ数学テストスクリプトで GeometryWeightedTests と GeometryWeightedBenchmarks（benchmarks.log）も実行します。Raven/Geometry/Core、Topology、Delaunay、Voronoi、Weighted の .cpp と Math/Precision/RobustPredicate.cpp を一緒にリンクします。power test（1D・2D・3D）の独立参照（scripts/generate-predicate-reference.py が Python fractions で生成した表）との一致、重みが等しい場合の InCircle / InSphere との一致、regular triangulation（全点との総当たりの空 power circle 検査、持ち上げた点の下側凸包との一致、hidden site、凸包の辺上・延長上の点、重複点、同一直線上、重みの変更、重みの平行移動不変性、3 種類の挿入順序）、power diagram（power center の等 power 性、双対隣接、半直線の向き、総当たりの参照実装との一致、面積和、power 最小条件、空セル、面積の偏微分と中心差分の一致）を検証します。Linux の g++ 13 / clang++ 18 / g++ ASan+UBSan で成功、MSVC は未実行です。
