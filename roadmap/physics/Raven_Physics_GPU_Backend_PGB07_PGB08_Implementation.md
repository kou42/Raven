---
schema_version: 1
id: raven-physics-gpu-backend-pgb07-pgb08-implementation
title: "Raven Physics GPU Backend — PGB07・PGB08 実機での計測と外部利用の仕上げ"
category: physics
document_type: implementation-record
parent_id: raven-physics-gpu-backend
verification: partial
reviewed_at: "2027-01-02"
scope: "GPU実機でのテストと時間の計測の手順、Backendごとの外部利用例、CI、利用手順書。"
status_evidence: "計測の手順は、GPUのないWindowsのCIで最後まで動くことを確認。DirectX 12はWARPで成功。利用例はLinux（OpenGL、Vulkanのllvmpipe）とWindows（DirectX 12のWARP）で成功。GPU実機でのテストと計測は未実行で、PGB07の完了条件は満たしていない。"
tags: [physics, gpu, opengl, vulkan, directx12, performance, ci, standalone]
---

# PGB07・PGB08 — 実機での計測と外部利用の仕上げ

- 親計画: [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md)
- 基準: `73ba1696`（#695マージ後）
- 承認: 2027-01-02 08:40 JST、ユーザーの「PGB07、PGB08をまとめて対応」の依頼。1つのPRで、コミットをIDごとに分けた。
- 利用手順: [物理ライブラリのGPU利用ガイド](../../docs/Physics/PhysicsGPUGuide.md)
- 前のID: [PGB05・PGB06](Raven_Physics_GPU_Backend_PGB05_PGB06_Implementation.md)

製品の計算と契約は変えていない。製品側の変更は、`GPUPhysicsShader.h` の古くなったコメントだけである。

## 1. PGB07 — GPU実機のテストと計測

### 手順

Visual Studio 2022のあるWindowsで、次を実行する。CMakeがPATHにない場合は、Visual Studioに含まれるものを使う。出力先は、チェックアウトの外の新しいフォルダにする。

```powershell
./scripts/measure-windows-gpu-physics.ps1 -OutputDirectory <出力先> -InstallVulkanSdk
```

| 実行するもの | 構成 |
| --- | --- |
| 独立したBackendのテスト（OpenGL、Vulkan、DirectX 12） | Debug、Release |
| 外部の利用例 | Release |
| 時間の計測（`--benchmark`） | Release |
| Raven本体の計算の統合テスト（Backendごとに6件） | Debug（検証レイヤーあり）、Release |

- GPU名、ドライバー、OS、コミット、項目ごとの終了コードと時間を `results.json` に書く。1件が失敗しても残りを続ける。
- `-Backends` と `-SkipIntegration` で範囲を狭められる。

### 計測の内容

独立したテストのプログラムに `--benchmark` を加えた。どのBackendも同じコード（`GPUBackendBenchmark.cpp`）で計測し、5回の中央値をCSVで出力する。

| 種類 | 条件 |
| --- | --- |
| SPHの20回分の時間（CPU、GPU）と位置の差 | 粒子125、4,096、32,768個。固定刻みと可変刻み |
| 送信をまとめる回数による違い | 粒子125、4,096個。1、2、4、10回ごとと既定 |
| Bufferの作成と読み戻し | 64 KiB、1 MiB、16 MiB |

CPU側は1スレッドで計算する。`SPHExecution` がJobSystemを渡さないためである。

### GPU実機の結果

**未実行。** この作業の環境からは、GPU実機を使えなかった。PGB07の完了条件（GPU名、ドライバー、構成、結果、時間の記録）は満たしていない。次も、実機の結果が出るまで決められない。

- PGB00の数値（64 Dispatch、8件、5秒）を見直すか
- VulkanのBufferを、CPUから書けるメモリに置いたままにするか
- GPUがCPUより速くなる粒子の数

### 手順の試運転

GPUのないGitHubのWindows環境（windows-2022、Microsoft Hyper-V Video）で、手順を最後まで実行した（[実行結果](https://github.com/kou42/Raven/actions/runs/53219829287)）。GPU実機の結果ではない。

| 対象 | 結果 |
| --- | --- |
| 準備とビルド（独立したテスト、利用例、Raven本体のテスト） | 7件すべて成功 |
| DirectX 12の独立したテスト、計測、本体の統合テスト | 15件すべて成功。WARP（CPUで動く実装）で動いた |
| OpenGLとVulkanの独立したテスト、計測、本体の統合テスト | 30件すべて失敗。GPUがなく、Contextを作れない |
| 利用例（4個を1件として実行） | 失敗。CPUとDirectX 12は成功し、OpenGLとVulkanはContextを作れない |

この実行は、失敗を31件として終了コード1を返した。GPUのない環境での想定どおりの動作である。

### ソフトウェア描画での計測

計測プログラムが動くことの確認であり、GPUの性能を表さない。3つの環境は機械が異なるため、互いに比べられない。単位はms、粒子4,096個を20回進めた時間である。

| 環境 | 固定刻み CPU | 固定刻み GPU側 | 可変刻み CPU | 可変刻み GPU側 | 位置の差の最大（m） |
| --- | --- | --- | --- | --- | --- |
| Linux、OpenGL、llvmpipe | 104.6 | 211.0 | 109.6 | 334.0 | 2.98e-7 |
| Linux、Vulkan、llvmpipe | 112.6 | 202.5 | 112.4 | 306.2 | 4.17e-7 |
| Windows、DirectX 12、WARP | 191.6 | 718.3 | 192.3 | 796.3 | 2.98e-7 |


## 2. PGB08 — 外部の利用例、CI、手順書

### 利用例

`Root/Tests/PhysicsStandalone/ConsumerGPU` の1つのプログラムを、Backendごとの例へ分けた。OpenGL、Vulkan、DirectX 12と、GPUを渡さずCPUで動かす例がある。SPHを進める部分は共通である。有効にしたBackendの例だけがビルドされ、`ctest` で実行できる。

### CI

`physics-standalone.yml` に2件を加えた。

| 構成（Release） | 内容 |
| --- | --- |
| ubuntu-24.04、Vulkan | llvmpipe（CPUで動くVulkan）で、テストと利用例を実行する |
| windows-2022、Vulkan | テストと利用例をビルドする。CPUのテストと、CPUで動く例だけを実行する |

- WindowsのDirectX 12（WARPで実行）は、PGB05・PGB06で追加済みである。
- WindowsのCIでは、Vulkanのテストを実行しない。`scripts/test-physics-standalone.py` の `--skip-gpu-execution` で明示し、報告には `built only` と書く。

### 手順書

[利用ガイド](../../docs/Physics/PhysicsGPUGuide.md) に、必要なもの、例の動かし方、組み込み方、対応表、制限、失敗の理由の一覧をまとめた。

手順書のVulkan（Linux）のコマンドを、別のフォルダへコピーした例で順に実行し、成功した（llvmpipe）。DirectX 12（Windows）の構成は、CIが同じ例をビルドして実行する。

## 3. PHS09への引き渡し

インストールと再配布はPHS09で扱う。確認した事実は次のとおり。

| 項目 | 現在の状態 |
| --- | --- |
| シェーダーのバイナリ | SPIR-VとDXILが各20個。ビルド先の `raven-physics-shaders` に作る。インストールの規則はない |
| `.source` ファイル | バイナリごとに、変換に使ったソースの写しを作る。読み込み時にソースのフォルダを渡さない場合は不要 |
| OpenGLのシェーダー | `Assets/Shaders` のGLSLと `.inc` を実行時に読む |
| シェーダーの場所 | 利用側が実行時に渡す。インストール先から場所を渡す仕組みはない |
| 公開ヘッダー | `VulkanComputeContext.h` と `DX12ComputeContext.h` は、VulkanとDirectX 12の型を含まない。OpenGLの利用側には `glad.h` とGLFWが必要 |
| 実行時のライブラリ | VulkanはLoader（Linuxでは `libvulkan.so.1`）、DirectX 12は `d3d12` と `dxgi`、OpenGLはGLFW |
| ビルドだけに使うもの | `glslc`、`dxc`。実行時には使わない |
| CMake | 依存先の探索は `add_subdirectory` だけで確認した。`find_package` 用の設定ファイルはない |
| `glad.c` | `RavenPhysicsGPUOpenGL` の中にコンパイルされる |
| Raven自体のライセンス | リポジトリにライセンスのファイルがない |
| 第三者のライセンス | GLFWと `khrplatform.h` は、ヘッダーに条件の記載がある。`glad.h` と `glad.c` には記載がない。再配布の可否は判断していない |

## 4. 未確認

- **GPU実機:** NVIDIA、AMD、Intelのどのメーカーでも、独立したテスト、統合テスト、計測のどれも実行していない。
- WindowsでのOpenGLとVulkanの独立したテストの実行。ビルドだけを確認した。
- LinuxのGPU実機。
- 画面を使うScene描画の統合テスト。
