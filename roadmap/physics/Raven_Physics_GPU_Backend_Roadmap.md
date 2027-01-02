---
schema_version: 1
id: raven-physics-gpu-backend
title: "Raven Physics GPU Backend — Vulkan / DirectX 12の独立実行環境ロードマップ"
category: physics
document_type: roadmap
status: in-progress
verification: partial
reviewed_at: "2027-01-02"
scope: "GPUの物理計算を、Scene描画なしのVulkanとDirectX 12で外部から使えるようにする。"
status_evidence: "本文§2（コード調査とシェーダーのコンパイル確認）・§7（承認記録）。PGB00で実行の契約と既存テストの基準を記録。PGB01でEncoderをScene描画用Contextから分離。PGB02〜PGB04でシェーダーの供給とVulkanの独立実行環境を追加。PGB05・PGB06でDirectX 12の独立実行環境とHLSLの流体を追加。PGB07・PGB08で計測の手順、Backendごとの利用例、CI、利用手順書を追加。GPU実機（NVIDIA RTX 3080、Windows）で統合テスト36件、OpenGLとDirectX 12の独立したテスト、計測に成功。Vulkanの独立したテストは、Loaderの通知による失敗を直して成功。AMDとIntelは未確認。"
dependencies:
  - raven-physics-standalone
tags: [physics, gpu, vulkan, directx12, rhi, compute, standalone]
---

# Raven Physics GPU Backend — Vulkan / DirectX 12の独立実行環境ロードマップ

- 作成日: 2027-01-02 JST
- 基準: `da2c6c96`（[#690](https://github.com/kou42/Raven/pull/690) マージ後）
- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)。PHS08で見送った範囲を引き継ぐ。
- 関連: [GPU Compute Foundation](../rhi/Raven_GPU_Compute_Foundation_Roadmap.md)、[RHI統一](../rhi/RAVEN_RHI_UNIFICATION_ROADMAP.md)
- ステータス: **in-progress**。PGB00〜PGB06（契約と基準、Encoderの分離、シェーダーの供給、VulkanとDirectX 12の独立実行環境と流体）とPGB08（利用例、CI、手順書）はマージ済み。PGB07はGPU実機で実行し、結果の記録と、見つかった問題の修正がレビュー待ち。
- 契約と計測結果: [PGB00 基準と契約](Raven_Physics_GPU_Backend_PGB00_Contract.md)
- 実装記録: [PGB01](Raven_Physics_GPU_Backend_PGB01_Implementation.md)、[PGB02〜PGB04](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md)、[PGB05・PGB06](Raven_Physics_GPU_Backend_PGB05_PGB06_Implementation.md)、[PGB07・PGB08](Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md)
- 利用手順: [物理ライブラリのGPU利用ガイド](../../docs/Physics/PhysicsGPUGuide.md)

## 1. 目的と範囲

### 終了時にできること

- 外部のC++アプリが、`Raven::PhysicsGPUVulkan` または `Raven::PhysicsGPUDX12` を選んで、PHS08と同じ計算を実行できる。
- ウィンドウ、SwapChain、Raven本体のRendererとSceneを必要としない。
- 使えない環境では理由を返す。固定刻みのSPHは、PHS08と同じ条件でCPUへ切り替わる。
- Raven本体の描画と計算の結果は変わらない。

### 対象外

- 新しい物理計算、計算式と既定値の変更。
- 計算専用Queue、複数GPU、Metal / macOS。
- 利用側が作った `VkDevice` / `ID3D12Device` の共有。必要になった時点で別に計画する。
- SPHの比較用の近傍探索（Compact系）と計測用カウンター。既存の製品経路ではなく、`GPUSPH::PrepareFixedStep` の引数で選ぶ比較用の機能である。
- インストールと再配布。PHS09で扱う。

## 2. 現状（確認した事実）

### 2.1 実行環境

| 項目 | Vulkan | DirectX 12 |
| --- | --- | --- |
| 計算の命令記録 | `VulkanCompute.cpp`（858行） | `DX12Compute.cpp`（695行） |
| 依存するContext | `VulkanSceneContext` | `DX12SceneContext` |
| Contextから使う機能 | 所属の識別、Deviceの所有者、記録中の命令、計算の予約、間接描画の可否の5種類 | 左に加えて、時刻の周波数 |
| ウィンドウへの依存 | `Init` がWindowを受け取り、SurfaceとSwapChainを作る | `Init` がWindowを受け取り、SwapChainを作る |
| 計算の実行時期 | 描画フレームの前に1件だけ予約できる | 同左 |

- **Vulkanの初期化:** `VulkanInstance` は、GLFWからSurface用の拡張を取得できないと失敗する。`VulkanDevice` は `VK_KHR_swapchain` を必須にし、Graphics Queueを使う。
- **DirectX 12のGPU選択:** `DX12Adapter` は、WARPなどのソフトウェアのGPUを除外する。

### 2.2 実行方式の違い

OpenGLのEncoderは、`Dispatch` を呼んだ時点で命令を発行する。Vulkan / DirectX 12のEncoderは、`QueueFrame` で予約した処理の中でしか記録できない。

`GPUSPH`、`GPUGridFluid`、`SPHExecution` は `QueueFrame` を使わず、`Dispatch` と読み戻しを直接呼ぶ。このため、実行環境を分けるだけでは流体は動かない。

### 2.3 シェーダー

| 計算 | OpenGL（GLSL） | Vulkan（同じGLSLからSPIR-V） | DirectX 12（HLSL） |
| --- | --- | --- | --- |
| 密・疎なSDF、Poisson、集計、AMR拡散 | あり | 既存テストに経路あり（今回は未実行） | あり |
| 格子の流体 | あり | コンパイルできる。計算クラスでの使用は未確認 | **なし** |
| SPH | あり | コンパイルできる。`GPUSPH` がSPIR-Vを渡せない | **なし** |

基準のコミットのシェーダーを `glslc`（Ubuntu 24.04）で確認した結果:

- 格子の流体の2種類、固定刻みSPHの5段階、可変刻みSPHの8段階が、ソースの変更なしでSPIR-Vになり、`spirv-val --target-env vulkan1.0` も通った。
- 可変刻みSPHの最大速度を求める段階（`CFL_REDUCE`）だけが倍精度（`Float64`）を使う。現在の `VulkanDevice` は、倍精度を含む任意の機能をすべて無効にしてDeviceを作る。
- `GPUSPH` は、段階ごとの `#define` をGLSLの文字列へ実行時に差し込む。バイナリでは同じ方法を使えない。

### 2.4 この環境で試したこと

Ubuntu 24.04、Mesa llvmpipe（CPUで動くソフトウェア描画）で、画面のない状態の使い捨てプログラムを実行した。

- 拡張を1つも有効にせずに、VulkanのInstanceとDeviceを作れた。
- 上のSPHのSPIR-Vから、計算用のPipelineを作れた。計算の実行と結果の比較はしていない。

GPU実機とDirectX 12では何も試していない。

## 3. 設計方針

```mermaid
flowchart TD
  APP[外部アプリ] --> VK[Raven::PhysicsGPUVulkan]
  APP --> DX[Raven::PhysicsGPUDX12]
  VK --> GPU[Raven::PhysicsGPU]
  DX --> GPU
  GPU --> CPU[Raven::PhysicsCPU]
  VK --> VE[Vulkanの計算Encoder]
  DX --> DE[DirectX 12の計算Encoder]
  SCENE[Raven本体のScene描画] --> VE
  SCENE --> DE
```

1. **Encoderは1つ:** 計算の命令記録を複製しない。Scene描画用と独立用が、同じEncoderを使う。
2. **境界は小さく:** Encoderが必要とする機能（§2.1）だけを、Backendごとの内部の型に分ける。公開の `RHICompute.h` へVulkanやDirectXの型を出さない。
3. **独立用は即時実行に見せる:** 独立用のEncoderは、`Dispatch` を自分の命令リストへ記録し、必要な時点でGPUへ送る。これにより、計算クラスをOpenGLと同じ呼び出し方で使える。Scene描画用は、現在の `QueueFrame` のまま変えない。
4. **送信の時点を決める:** 読み戻しの確認、完了の追跡、明示の送信で必ずGPUへ送る。読み戻しの確認は待たずに、状態だけを返す。送信前の命令数に上限を設けるかはPGB00で決める。
5. **シェーダーは事前に作る:** 実行時にコンパイラを使わない。SPIR-VとDXILは、そのBackendを有効にしたときだけビルドで作る。利用側が用意したファイルも渡せるようにする。
6. **SDKの範囲:** CPUだけ、または `Raven::PhysicsGPU` だけの構成では、Vulkan SDK、DirectX、シェーダーコンパイラを探さない。
7. **既定は無効:** 2つのターゲットのoptionは既定でOFFにする。

方針3は、PGB00の試作で確認し、採用した。送信の時点などの詳細は [PGB00の契約](Raven_Physics_GPU_Backend_PGB00_Contract.md) の§3にある。採用しなかった案は、計算クラス側を `QueueFrame` へ対応させる方法である。この場合、`SPHExecution` が1回の呼び出しの中で計算と読み戻しを終える契約を変える必要がある。

## 4. マイルストーン

| ID | 内容 | 前提 | 確認できる環境 |
| --- | --- | --- | --- |
| PGB00 | 基準と契約の確定 | PHS08 | 調査とLinux / WindowsのCI |
| PGB01 | 計算EncoderとScene描画用Contextの分離 | PGB00 | Linux（Vulkan）、Windows実機 |
| PGB02 | シェーダーのビルドと供給 | PGB00 | Linux（SPIR-V）、Windows（DXIL） |
| PGB03 | Vulkanの独立実行環境 | PGB01、PGB02 | Linux（ソフトウェア）、Windows実機 |
| PGB04 | Vulkanでの流体（SPH・格子） | PGB03 | 同上 |
| PGB05 | DirectX 12の独立実行環境 | PGB01、PGB02 | Windows |
| PGB06 | DirectX 12での流体（HLSLの追加） | PGB04、PGB05 | Windows |
| PGB07 | GPU実機の回帰と性能 | PGB04、PGB06 | Windows実機 |
| PGB08 | 外部利用の例、CI、文書の仕上げ | PGB07 | CI |

VulkanとDirectX 12は、PGB03以降を別々に進められる。Vulkanを先に置いた理由は、流体のシェーダーを新しく書かずに済み、Linuxのソフトウェア描画でも確認できるためである。

### PGB00 — 基準と契約の確定

- **対象:** 文書と使い捨ての計測だけ。製品コードは変えない。
- **作業:**
  - 送信の時点、命令数の上限、同時に待てる送信の数、失敗後の状態を決める。
  - 命令の記録中のResource作成を許すかを決める。現在のEncoderは許していない。
  - 必要なVulkanのバージョン、機能、拡張と、DirectX 12のFeature Level、Shader Modelを決める。
  - 既存のVulkan / DirectX 12の統合テストを基準のコミットで実行し、結果と時間を記録する。
  - WindowsのCIでWARPを使えるか、`dxc` を取得できるかを確認する。
- **完了条件:** 上の決定と、既存テストの基準の結果が記録されている。

### PGB01 — 計算EncoderとScene描画用Contextの分離

- **対象:** `VulkanCompute.cpp`、`DX12Compute.cpp`、`VulkanSceneContext`、`DX12SceneContext`、各 `SceneRHIDevice`。
- **作業:** Encoderが使うContextの機能を、Backendごとの内部の型へ分ける。Scene描画用Contextがその型を実装する。記録中のフレーム、Resource作成の可否、結果の確認、DirectX 12のBufferの状態の初期化も、この型へ移す（PGB00 §2.1）。
- **着手前:** GPU統合テストのWindowsビルドのエラーを直す（PGB00 §7）。
- **テスト:** 既存のVulkan / DirectX 12の計算と描画の統合テスト、検証レイヤー。Linuxでは構文検査とVulkanのソフトウェア描画。
- **完了条件:** Raven本体の結果が変わらない。EncoderがScene描画用Contextのヘッダーを読み込まない。
- **リスク:** Raven本体の描画に使うコードを変更する。フレームの完了通知とResourceの解放順を変えない。

### PGB02 — シェーダーのビルドと供給

- **対象:** `LoadGPUPhysicsShader`、CMake、`GPUSPH` のシェーダーの受け取り方。
- **作業:**
  - Backendを指定してシェーダーを読む入口を加える。既存のOpenGLの入口は残す。
  - SPIR-Vを `glslc`、DXILを `dxc` で作る任意のビルド手順を加える。ファイルの一覧は1か所に置く。
  - `GPUSPH` が、段階ごとのバイナリを受け取れるようにする。文字列を渡す既存の使い方は維持する。
  - 固定刻みの5段階と可変刻みの8段階を対象にする。
- **テスト:** 全対象のコンパイルと形式の検査、欠けたファイル、別Backendのファイル、古いファイルの拒否。OpenGLの結果が変わらないこと。
- **完了条件:** VulkanとDirectX 12の既存の計算（流体以外）が、新しい入口から読める。CPUだけの構成でコンパイラを探さない。
- **リスク:** GLSLとバイナリの内容がずれる。ビルドの依存関係で作り直し、手作業の複製を置かない。

### PGB03 — Vulkanの独立実行環境

- **対象:** `VulkanInstance`、`VulkanDevice`、新しい独立用Context、`Raven::PhysicsGPUVulkan`。
- **作業:**
  - SurfaceとSwapChainなしで初期化できるようにする。Raven本体の初期化の条件は変えない。
  - 計算に使えるQueueを選ぶ。描画できないGPUも候補に含めるかはPGB00で決める。
  - 命令リスト、Fence、読み戻し、Resourceの解放を独立用Contextが管理する。
  - 集計、Poisson、AMR、密・疎なSDFを動かす。
- **テスト:** PHS08と同じ失敗の注入、別Encoderの拒否、作り直し、CPUとの比較、検証レイヤーのエラー0件、画面のない環境での実行。
- **完了条件:** 外部の利用例が、GLFWとウィンドウなしで動く。Raven本体の回帰が変わらない。
- **リスク:** 完了前のResourceの解放、Device喪失の扱い。

### PGB04 — Vulkanでの流体

- **対象:** `GPUSPH`、`GPUSPHFallback`、`SPHExecution`、`GPUGridFluid`。
- **作業:** 固定刻みと可変刻みのSPH、格子の流体を独立用Contextで動かす。可変刻みは、倍精度に対応するGPUでだけ有効にするか、単精度だけの計算へ変えるかを、計測してから決める。変える場合はOpenGLの結果との差を示して承認を得る。
- **テスト:** PHS08のOpenGLと同じ比較と許容差、実行中の失敗からのCPUへの切り替え、近傍格子の外へ出た場合。
- **完了条件:** SPHと格子の流体が、OpenGLと同じ許容差を満たす。倍精度のないGPUでは理由を返す。

### PGB05 — DirectX 12の独立実行環境

- **対象:** `DX12Factory`、`DX12Adapter`、`DX12Device`、新しい独立用Context、`Raven::PhysicsGPUDX12`。Windowsだけを対象にする。
- **作業:** SwapChainなしで初期化し、命令リスト、Fence、読み戻しを管理する。WARPは、利用側かテストが明示した場合だけ選べるようにする。流体以外の計算を動かす。
- **テスト:** PGB03と同じ項目とDebug Layer。
- **完了条件:** 外部の利用例がウィンドウなしで動く。Raven本体の回帰が変わらない。
- **リスク:** 送信ごとにBufferの状態が戻る規則。現在のEncoderはフレーム単位を前提に追跡している。

### PGB06 — DirectX 12での流体

- **対象:** 新しい `GPUSPH.hlsl` と `GPUGridFluid.hlsl`、`GPUSPH`、`GPUGridFluid`。
- **作業:** GLSLと同じ計算をHLSLで書く。データの並びと定数の対応を1か所に記録する。SPHは固定刻みを先に完成させ、次に可変刻みを加える。
- **テスト:** 同じ入力でOpenGL、Vulkan、CPUと比較する。段階ごとの中間結果も比べる。
- **完了条件:** PGB04と同じ許容差を満たす。
- **リスク:** 2つの言語で同じ計算を保守する。片方だけの変更を検出するテストを用意する。

### PGB07 — GPU実機の回帰と性能

- **対象:** 新しいコードを加えず、確認と記録をする。問題が見つかれば範囲を示して承認を得る。
- **作業:** WindowsのGPU実機で、3つのBackendの独立テストと既存の統合テストを実行する。OpenGLの実機の確認はPHS08の未達の項目でもあり、ここで同時に行う。同じ誤差の条件で、CPUとの時間と、送信と読み戻しの時間を計測する。
- **完了条件:** GPU名、ドライバー、構成、結果、時間が記録されている。確認していないメーカーのGPUを明記する。

### PGB08 — 外部利用の例、CI、文書の仕上げ

- **作業:** 外部の利用例をBackendごとに用意する。CIへ、Linuxのソフトウェア描画でのVulkanと、WindowsのVulkan / DirectX 12のビルドを加える。WARPでの実行は、PGB00の結果に従う。利用手順、対応表、制限、失敗の理由の一覧を書く。
- **完了条件:** 手順書だけで外部の利用例を動かせる。インストールと再配布に必要な項目をPHS09へ引き渡す。

## 5. 全体の完了条件

- `Raven::PhysicsCPU` と `Raven::PhysicsGPU` の依存が増えていない。
- 採用したBackendで、PHS08の対象の計算がGPU実機で成功している。
- 検証レイヤーとDebug Layerのエラーがない。
- Raven本体の既存の統合テストが、変更前と同じ結果になる。
- 確認していないGPU、OS、ドライバーが明記されている。

ソフトウェア描画とWARPの成功は、GPU実機の成功として扱わない。

## 6. 主なリスク

| リスク | 対応 |
| --- | --- |
| Scene描画用の計算経路への影響 | PGB01を独立したPRにし、変更前後を実機で比べる |
| 細かい送信による遅さ | PGB00で計測し、まとめて送る単位を決める |
| GLSLとHLSLの結果のずれ | 段階ごとに比較し、許容差を変えるときは承認を得る |
| 可変刻みSPHの倍精度 | 対応しないGPUでは理由を返す。計算を変える場合は別に承認を得る |
| シェーダーコンパイラと再配布の条件 | ビルドの手順はPGB02、再配布の条件の確認はPHS09で行う |

RHI統一ロードマップは、2027-01-02時点でRU10〜RU13が「実装済み・検証待ち」である。PGB01の開始前に、対象のファイルに未マージの変更がないことを確認する。

## 7. 承認と進捗の記録

各IDは1つの承認と1つのPRで進める。まとめる場合は、ユーザーの指示を記録する。開始前に対象、テスト、完了条件、リスクを示して承認を得る。

| ID | 承認 | 実装 | 検証 | 証拠 |
| --- | --- | --- | --- | --- |
| PGB00 | 開始依頼（2027-01-02 00:34 JST） | MERGED（[#692](https://github.com/kou42/Raven/pull/692)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB00 基準と契約](Raven_Physics_GPU_Backend_PGB00_Contract.md) |
| PGB01 | 開始依頼（2027-01-02 04:25 JST） | MERGED（[#693](https://github.com/kou42/Raven/pull/693)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB01 実装記録](Raven_Physics_GPU_Backend_PGB01_Implementation.md) |
| PGB02 | 開始依頼（2027-01-02 05:24 JST） | MERGED（[#694](https://github.com/kou42/Raven/pull/694)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB02〜PGB04 実装記録](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md) |
| PGB03 | 開始依頼（2027-01-02 05:24 JST） | MERGED（[#694](https://github.com/kou42/Raven/pull/694)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB02〜PGB04 実装記録](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md) |
| PGB04 | 開始依頼（2027-01-02 05:24 JST） | MERGED（[#694](https://github.com/kou42/Raven/pull/694)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB02〜PGB04 実装記録](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md) |
| PGB05 | 開始依頼（2027-01-02 06:40 JST） | MERGED（[#695](https://github.com/kou42/Raven/pull/695)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB05・PGB06 実装記録](Raven_Physics_GPU_Backend_PGB05_PGB06_Implementation.md) |
| PGB06 | 開始依頼（2027-01-02 06:40 JST） | MERGED（[#695](https://github.com/kou42/Raven/pull/695)） | PARTIAL（ソフトウェア実行のみ。GPU実機は未確認） | [PGB05・PGB06 実装記録](Raven_Physics_GPU_Backend_PGB05_PGB06_Implementation.md) |
| PGB07 | 開始依頼（2027-01-02 08:40 JST） | 手順はMERGED（[#696](https://github.com/kou42/Raven/pull/696)）、実機の記録と修正はレビュー待ち（[#706](https://github.com/kou42/Raven/pull/706)） | PARTIAL（RTX 3080で3つのBackendとも成功。AMDとIntelは未確認） | [PGB07・PGB08 実装記録](Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md) |
| PGB08 | 開始依頼（2027-01-02 08:40 JST） | MERGED（[#696](https://github.com/kou42/Raven/pull/696)） | PARTIAL（CIはソフトウェア実行のみ。利用例はRTX 3080でも成功） | [PGB07・PGB08 実装記録](Raven_Physics_GPU_Backend_PGB07_PGB08_Implementation.md) |

2027-01-02: ユーザーの依頼（00:27 JST）により本書を作成。コードの調査、シェーダーのコンパイル、画面のない環境でのVulkanの初期化を確認した。製品コードは変更していない。

2027-01-02: ユーザーの依頼（00:34 JST）によりPGB00を実施。使い捨ての試作で、既存のSPHが即時実行の方式のままVulkanで動くことを確認し、契約を決めた。製品コードは変更していない。

2027-01-02: ユーザーの依頼（04:25 JST）により、GPU統合テストのWindowsビルドエラーを直し、PGB01を実施。計算EncoderをScene描画用Contextから分離した。Raven本体の動作は変えていない。

2027-01-02: ユーザーの依頼（05:24 JST、「PGB04までまとめて対応」）により、PGB02〜PGB04を1つのPRで実施。コンパイル済みシェーダーの供給、ウィンドウを使わないVulkanの計算Context、Vulkanでの流体を加えた。可変刻みのSPHは、倍精度に対応するGPUだけで有効にした。

2027-01-02: ユーザーの依頼（06:40 JST、「PGB06までまとめて対応」）により、PGB05とPGB06を1つのPRで実施。ウィンドウを使わないDirectX 12の計算Context、HLSLで書いたSPHと格子の流体、GLSLとHLSLの片方だけの変更の検出、WARPでのCIを加えた。

2027-01-02: ユーザーの依頼（08:40 JST、「PGB07、PGB08をまとめて対応」）により、PGB07とPGB08を1つのPRで実施。GPU実機のテストと計測を1つのスクリプトにまとめ、Backendごとの利用例、VulkanのCI、利用手順書を加えた。GPU実機での実行は残っている。

2027-01-03: ユーザーがPCの使用を許可し、RTX 3080でPGB07を実行した。数値の比較は3つのBackendともすべて成功し、時間を記録した。Vulkanの独立したテストは、他の製品のレイヤーに関する通知のため失敗した。ユーザーの承認（00:57 JST）を得て、この失敗と計測スクリプトの問題を直し、同じPCで15件すべての成功を確認した。

### 次の確認

- PGB07の記録と修正（#706）をレビューする。
- 実機の計測で見つかった、Vulkanの読み戻しの時間と、DirectX 12の可変刻みSPHの記録の時間を調べるか決める。変える場合は承認を得る。
- AMDとIntelのGPUは未確認。

## 8. 参照

- コード: `Root/Root/Raven/Platform/Vulkan/{VulkanCompute,VulkanInstance,VulkanDevice}.cpp`、`VulkanSceneContext.h`、`Root/Root/Raven/Platform/DirectX12/{DX12Compute,DX12Adapter}.cpp`、`DX12SceneContext.h`、`Root/Root/Raven/Physics/Fluid/{GPUSPH,GPUGridFluid,SPHExecution}.cpp`、`Root/Root/Raven/Renderer/RHI/RHICompute.h`、`Root/Root/Raven/Assets/Shaders`（いずれも `da2c6c96`）
- PHS08の結果: [PHS08 Implementation](Raven_Physics_Standalone_PHS08_Implementation.md)
- [IDXGIFactory4::EnumWarpAdapter（Microsoft Learn）](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgifactory4-enumwarpadapter)
- [VkPhysicalDeviceFeatures（Khronos）](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceFeatures.html)
