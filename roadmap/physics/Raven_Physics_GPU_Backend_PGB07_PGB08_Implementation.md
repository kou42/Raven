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
status_evidence: "計測の手順は、GPUのないWindowsのCIで最後まで動くことを確認。DirectX 12はWARPで成功。利用例はLinux（OpenGL、Vulkanのllvmpipe）とWindows（DirectX 12のWARP）で成功。GPU実機（NVIDIA RTX 3080、Windows）で、統合テスト36件、OpenGLとDirectX 12の独立したテスト、3つのBackendの計測に成功。Vulkanの独立したテストは、他の製品のレイヤーに関するLoaderの通知で失敗したが、修正後に成功。"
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

2027-01-02から翌日にかけて、ユーザーのPCで2回実行した。1回目のコミットは `dbed4c63`（#696に含まれる）、2回目は見つかった問題を直した `90f19ebf` である。2回目は、Raven本体の統合テストを実行していない。

| 項目 | 値 |
| --- | --- |
| GPU | NVIDIA GeForce RTX 3080 |
| ドライバー | 32.0.16.1060（OpenGLの表示は610.60） |
| CPU | Intel Core i9-10900K 3.70 GHz |
| OS | Windows 11 Home、ビルド26300 |

| 対象 | 1回目 | 2回目（修正後） |
| --- | --- | --- |
| Raven本体の計算の統合テスト（3つのBackend × 6種類 × Debug / Release） | 36件すべて成功 | 実行していない |
| 独立したテスト: OpenGL、DirectX 12（Debug / Release） | 成功。DirectX 12はDebug Layerの警告とエラーなし | 成功 |
| 独立したテスト: Vulkan（Debug / Release） | **失敗。** 数値の比較はすべて許容差の中で、最後の「検証の通知が0件」の確認で止まった | 成功。検証レイヤーは有効で、警告とエラーなし |
| 利用例 | 4件すべて成功 | 成功 |
| 時間の計測 | 3つのBackendとも完了 | 3つのBackendとも完了 |

**1回目のVulkanのテストの失敗:** 届いた通知は14件で、すべて同じ内容だった。Epic Games Launcherのオーバーレイのレイヤーが重複しているため片方を除いた、というVulkan Loaderの通知である。計算に対する警告とエラーはなかった。Linuxでも、別のレイヤーを無効にしたときのLoaderの通知14件で、同じ確認が失敗することを再現した。ユーザーの承認（2027-01-03 00:57 JST）を得て、`VulkanComputeContext` が、Loaderの警告を検証の通知として渡さないようにした。Loaderのエラーは、これまでどおり渡す。

独立したテストの差（1回目の、Debug / Releaseの各2回の比較のうち最大）:

| Backend | SPHの位置の差（m） | 可変刻みSPHの位置の差（m） | 格子の流体の衝突の差 | Poissonの差 | AMRの差 |
| --- | --- | --- | --- | --- | --- |
| OpenGL | 1.19e-7 | 1.19e-7 | 1.77e-6 | 9.54e-7 | 4.89e-7 |
| Vulkan | 8.94e-8 | 1.04e-7 | 6.62e-7 | 9.54e-7 | 4.89e-7 |
| DirectX 12 | 8.94e-8 | 8.94e-8 | 6.24e-7 | 9.54e-7 | 4.89e-7 |

#### SPHの20回分の時間

単位はms、5回の中央値である。表は1回目の値である。GPU側は、準備、記録、待ち、読み戻しを含む。CPU側は1スレッドである。

| 刻み | 粒子 | CPU | OpenGL | Vulkan | DirectX 12 |
| --- | --- | --- | --- | --- | --- |
| 固定 | 125 | 4.9〜6.1 | 31.6 | 24.4 | 31.4 |
| 固定 | 4,096 | 147〜148 | 24.0 | 25.5 | 30.8 |
| 固定 | 32,768 | 1,741〜1,780 | 45.4 | 65.1 | 45.3 |
| 可変 | 125 | 4.4〜8.2 | 42.7 | 29.7 | 381.1 |
| 可変 | 4,096 | 148〜151 | 29.9 | 38.5 | 314.1 |
| 可変 | 32,768 | 1,751〜1,760 | 45.5 | 75.5 | 312.6 |

- 次の関係は、2回目でも同じだった。
- 125個では、3つともCPUの方が速い。32,768個では、3つともGPUの方が速い。
- 4,096個では、DirectX 12の可変刻みだけがCPUより遅く、ほかはGPUの方が速い。
- DirectX 12の可変刻みは、命令の記録だけで299〜370 msかかる。固定刻みの記録は8〜10 msである。この差の原因は調べていない。

#### 送信をまとめる回数

1回目の、20回分の合計時間（ms）。「既定」は64 Dispatchごとの送信である。

| 粒子 | Backend | 1回ごと | 2回 | 4回 | 10回 | 既定 |
| --- | --- | --- | --- | --- | --- | --- |
| 125 | OpenGL | 32.4 | 32.6 | 31.5 | 27.5 | 13.9 |
| 125 | Vulkan | 25.9 | 27.9 | 19.7 | 14.9 | 16.4 |
| 125 | DirectX 12 | 30.0 | 30.2 | 30.9 | 30.9 | 31.2 |
| 4,096 | OpenGL | 43.6 | 20.6 | 20.6 | 20.8 | 21.0 |
| 4,096 | Vulkan | 27.1 | 22.4 | 22.4 | 22.5 | 23.2 |
| 4,096 | DirectX 12 | 31.6 | 30.1 | 26.3 | 30.7 | 31.1 |

#### Bufferの作成と読み戻し

1回目の値で、単位はms。

| 大きさ | OpenGL 作成 / 読み戻し | Vulkan 作成 / 読み戻し | DirectX 12 作成 / 読み戻し |
| --- | --- | --- | --- |
| 64 KiB | 0.07 / 0.16 | 0.14 / 0.76 | 1.41 / 1.57 |
| 1 MiB | 0.61 / 1.05 | 0.28 / 4.82 | 2.55 / 4.05 |
| 16 MiB | 7.85 / 8.16 | 1.69 / 53.43 | 3.88 / 11.41 |

#### 実機の結果を受けた判断

- **PGB00の数値（64 Dispatch、8件、5秒）:** 変えない。5秒の上限に達した失敗はなかった。送信をまとめる回数の時間は、2回の実行の間で差が大きい。たとえばDirectX 12の4,096個の既定は31.1 msと46.3 ms、OpenGLの125個の既定は13.9 msと5.0 msだった。この結果から、数値を変える根拠は得られない。8件の上限に達したかどうかは、計測していない。
- **VulkanのBufferの置き場所:** 変えていない。16 MiBの読み戻しは、1回目にOpenGLの約6.5倍、DirectX 12の約4.7倍、2回目に約7.5倍と約6.4倍の時間がかかった。見直しの候補として残す。変える場合は承認を得る。
- **GPUがCPUより速くなる粒子の数:** 固定刻みでは、3つとも125個と4,096個の間にある。間の個数は計測していない。

#### 計測の条件と、直したスクリプト

- デスクトップアプリを起動したまま計測した。開始直前のGPUの使用率は、2回とも6%だった。時間への影響はわからない。
- 1回目は、スクリプトが次の1〜3のため書いてあるとおりには動かなかった。別の場所のチェックアウト、PowerShell 7.5.3、Visual Studio付属のCMake 3.31.6を使い、2回に分けて実行した。同じ承認で4点を直し、2回目は、Windows PowerShell 5.1から1つのコマンドで最後まで動いた（15件すべて成功）。
  1. 出力先の名前がチェックアウトの名前で始まると、外にあっても拒否する。
  2. Windows PowerShell 5.1（日本語環境）は、`bootstrap-windows-build.ps1` を構文エラーとして読めない。ファイルがBOMのないUTF-8である。
  3. PATHにある古いCMake（3.22.1）を選ぶ。必要なのは3.24以上である。
  4. Windows PowerShell 5.1では、`bootstrap-windows-build.ps1` がGLFWのZIPを開けない。1〜3を直した後に見つかった。
- 疎なSDFの統合テストで、帯の中の点の数がDirectX 12だけ1,894、OpenGLとVulkanは1,794だった。テストは成功している。違いの原因はわからない。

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

- AMDとIntelのGPU。NVIDIAも、RTX 3080の1機種だけで確認した。
- 修正後のコミットでの、Raven本体の統合テスト。修正は、独立ライブラリの `VulkanComputeContext` とスクリプトだけである。
- LinuxのGPU実機。
- 画面を使うScene描画の統合テスト。
