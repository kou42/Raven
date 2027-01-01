---
schema_version: 1
id: raven-physics-standalone-phs08-implementation
title: "Raven Physics Standalone — PHS08 GPU計算の任意ターゲット"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-02"
scope: "GPUの物理計算を、CPUライブラリから分けた任意のライブラリとして外部から使えるようにする。"
status_evidence: "Linux GCC 13.3でGPU無効（Serial/標準 Release）20 CTest、GPU有効（Jobs/Heap Debug・Release）各23 CTest＋外部Consumer、CPU依存監査、GPU archive監査、ASan/UBSan。Shaderの実行はMesa llvmpipe（ソフトウェア描画）のみ。GPU実機とWindowsは未実行。"
tags: [physics, standalone, gpu, rhi, compute, opengl]
---

# PHS08 — GPU計算の任意ターゲット

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [#689](https://github.com/kou42/Raven/pull/689) マージ後の `da73c97e`。
- 承認: 2027-01-01 23:52 JST、ユーザーからPHS08の対応の依頼を受領。
- 対象外: 配布（PHS09）、計算式と既定値の変更、RHIの新しい機能、Vulkan / DirectX 12の独立したBackend。

## 1. ターゲット

| ターゲット | 有効にするoption（既定はすべてOFF） | 必要なもの | 内容 |
| --- | --- | --- | --- |
| `Raven::PhysicsCPU` | `RAVEN_BUILD_PHYSICS_STANDALONE` | なし | 変更なし（131 cpp、両方無効で123 cpp） |
| `Raven::PhysicsGPU` | `RAVEN_PHYSICS_ENABLE_GPU` | なし | GPUを使う計算13 cpp。抽象的なCompute命令 `RHICompute.h` だけを使う |
| `Raven::PhysicsGPUOpenGL` | `RAVEN_PHYSICS_ENABLE_GPU_OPENGL` | GLFW 3.3以上 | OpenGLの実行環境3 cppと `glad.c` |

- 依存の向きは OpenGL → GPU → CPU。CPU側はGPU側を参照しない。
- GPUを無効にした構成では、GLFW、Vulkan SDK、Shaderコンパイラを探さない。GPUだけを有効にした構成も同じ。
- GLFWは利用側が用意する。CMakeターゲット `glfw` があればそれを使い、なければ `find_package` で探す。自動取得はしない。
- 一覧は `cmake/RavenPhysicsGPUSources.cmake`。

対象の計算: SPH（`GPUSPH`、`SPHExecution`、`GPUSPHFallback`）、格子の流体、密なSDF、疎なSDF、格子のPoisson、集計（Reduction）、1次元のAMR拡散、疎な格子の転送。

## 2. Backendの対応

| Backend | 独立ターゲット | 理由 |
| --- | --- | --- |
| OpenGL 4.3以上 | 採用 | EncoderがRendererとSceneに依存しない |
| Vulkan / DirectX 12 | 見送り | `VulkanCompute.cpp` と `DX12Compute.cpp` が、Scene描画用のDeviceとフレームの管理に結び付いている |

- Vulkan / DirectX 12を使う利用側は、自分の `RHIComputeCommandEncoder` と、コンパイル済みのShaderを渡せる。SPHと格子の流体はOpenGLのShaderだけに対応する。
- **ウィンドウ:** OpenGLのContextは必要になる。テストと外部例は、GLFWの表示しないウィンドウで作る。画面のないLinuxではX server（Xvfbなど）を使った。ウィンドウを全く作らない方法は確認していない。

## 3. 使い方と契約

1. GLFWなどでOpenGL 4.3以上のContextを作り、Currentにして、`gladLoadGLLoader` を呼ぶ。
2. `QueryOpenGLComputeCapabilities()` と `CreateOpenGLComputeCommandEncoder()` を呼ぶ。使えない環境では `Supported` がfalse、Encoderは `nullptr` になる。
3. `LoadGPUPhysicsShader(フォルダ, 種類)` でShaderを読み、計算クラスへ渡す。
4. 計算クラスとEncoderを、Contextより先に破棄する。

- **Shaderの場所:** フォルダを必ず渡す。既定の場所と探索はない。`.inc` の展開と、格子の流体の2種類の切り替えも行う。Raven本体の `PrepareGridFluidShaders` も同じ処理を使う。
- **Contextの登録:** `RegisterOpenGLContext` は任意。登録するとResourceが所属を持ち、別のContextでの誤使用を拒否する。登録しない場合は、作成したContextがCurrentの間に利用側が解放する。
- **Thread:** Contextを使うThreadから呼び出す。
- **glad:** `Raven::PhysicsGPUOpenGL` が `glad.c` を含む。利用側で別のgladをリンクする構成は確認していない。

## 4. CPUへの切り替え

自動で切り替わるのは、`SPHExecution` の `Auto`（固定刻み）と `GPUSPHFallback` だけである。

| 状況 | `Auto`・固定刻み | `GPU` 指定 | 確定状態 |
| --- | --- | --- | --- |
| 準備の時点で使えない（未対応、容量不足、Shaderや確保の失敗） | CPUで始める | 初期化が失敗 | 開始前の状態を保持 |
| 実行中の失敗（Dispatch、読み戻し、時間切れ） | 最後の確定状態から、未確定の区間をすべてCPUで計算し直す | 停止。`SwitchMode(CPU)` で確定状態から続けられる | 最後に読み戻した状態 |
| 粒子が近傍格子の外へ出た | 同上 | 同上 | 同上 |

- **CFLで刻みを決めるAdaptive:** 実行中の失敗では、`Auto` でも切り替わらない。
- **外部との連成が必要な場合:** `Auto` は最初からCPUを使う。
- **近傍格子の範囲:** GPUの近傍格子は開始時に固定される。箱の境界を使わない場合は、開始位置の範囲から1セル広い領域までである。
- **SPH以外:** 自動では切り替わらない。失敗を戻り値で返し、途中の結果は公開しない。格子の流体には同じ計算をするCPU実装がない。

## 5. 既存コードの変更

Raven本体の動作と公開の関数は変えていない。

- OpenGLのContextとResourceの対応表を、`OpenGLContext.cpp` から `OpenGLContextRegistry`（新規）へ移した。`OpenGLContext` の関数は同じ名前で残る。
- `OpenGLCompute.cpp` の2つの入口を、`OpenGLRHIDevice` のメンバーから独立した関数にした。`OpenGLRHIDevice` はそれを呼ぶ。
- `PrepareGridFluidShaders` の読み込みを `LoadGPUPhysicsShader` へ移した。

## 6. 検証

Ubuntu 24.04 x86-64 / GCC 13.3.0 / CMake 3.28.3。**Shaderを実行したのはMesa 25.2.8のllvmpipe（CPUで動くソフトウェア描画、OpenGL 4.5）だけで、GPU実機では実行していない。**

| 構成 | Root CTest | 外部Consumer |
| --- | ---: | ---: |
| GPU無効、Serial/標準 Release | 20/20 | CPU 1/1 |
| OpenGL有効、Jobs/Heap Debug・Release | 各23/23 | CPU 各1/1、GPU 各1/1 |

- **CPU側の分離:** GPUを有効にしても、CPU archiveの実依存は375ファイルでPHS07と同じ。Scene / Renderer / RHIは0。
- **GPU側の分離:** `Raven::PhysicsGPU` のarchiveは、GLFW、OpenGL、Vulkan、DirectX、Sceneの記号を参照しない。GLFWの探索を禁止しても構成できる。
- **`PhysicsStandalonePHS08`（GPUもSDKも不要）:** 計算をしない代用のEncoderで、未対応、容量不足、Pipeline・Buffer・Dispatch・読み戻しの失敗、時間切れ、別のEncoderの拒否、準備のやり直し、全Resourceの解放を確認した。SPHの切り替え後の結果は、最初からCPUで計算した結果とビット単位で一致した。
- **`PhysicsStandalonePHS08OpenGL`:** Contextを2回作り直し、登録の有無の両方で確認した。

| 計算 | CPUの計算または解析解との最大差 | 許容差 |
| --- | ---: | ---: |
| SPH 125粒子・20 Step、位置 | 8.9e-8 | 1e-5 |
| 同、速度 | 1.0e-5 | 1e-3 |
| 密・疎なSDF | 2.4e-7 | 1e-5 |
| 格子の流体の自由落下、速度 | 1e-6未満 | 1e-5 |
| Poisson 64セル・256反復 | 9.5e-7 | 2e-4 |
| AMR拡散 | 4.9e-7 | 1e-5 |

- **変更前後の比較:** 既存のOpenGL統合テスト（Compute基盤、FFT、疎なSDF、Reduction、AMR、疎な格子、Poisson）を変更前後のコードでllvmpipeに流し、全項目が成功した。時間以外の出力は一致した。`PrepareGridFluidShaders` が作るソースのハッシュも一致した。
- **ASan/UBSan:** 上の2つのテストで指摘なし。
- **構文検査:** `OpenGLContext.h`、`OpenGLCompute.h`、`SceneFluidSimulation` に関わる12 cppのうち11件は変更前後とも成功。`WindowsWindow.cpp` は `windows.h` がなく検査できない。

CIには、UbuntuのOpenGL（llvmpipe）と、WindowsのGPU有効・Backendなしの2構成を加えた。

## 7. 未検証・残課題

- **GPU実機:** NVIDIA、AMD、Intelのいずれでも、このPRのコードは実行していない。完了条件の「選択した実機Backendの回帰」は未達である。
- **Windows:** PRの作成前には実行していない。WindowsでのOpenGLターゲットの構成とビルドは、CIの対象にも入れていない。
- **Vulkan / DirectX 12:** 独立したBackendはない。既存のコードは変更しておらず、回帰も実行していない。
- **性能:** ソフトウェア描画のため、GPUとCPUの速度は比較していない。
- **Shaderの配布:** 利用側がリポジトリのShaderフォルダを指定する。インストール先への配置はPHS09で扱う。
