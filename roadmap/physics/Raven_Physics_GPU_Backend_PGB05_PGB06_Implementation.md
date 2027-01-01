---
schema_version: 1
id: raven-physics-gpu-backend-pgb05-pgb06-implementation
title: "Raven Physics GPU Backend — PGB05・PGB06 DirectX 12の独立実行環境と流体"
category: physics
document_type: implementation-record
parent_id: raven-physics-gpu-backend
verification: partial
reviewed_at: "2027-01-02"
scope: "ウィンドウを使わないDirectX 12の計算Contextと、HLSLで書いたSPHと格子の流体。"
status_evidence: "WindowsのCI（WARP、Debug Layerあり、DebugとRelease）で、CPUとの比較、失敗の注入、Deviceの喪失、外部の利用例。HLSLの計算はLinux（llvmpipe）でも確認。Raven本体のDirectX 12の計算テスト6件はWARPのDebugで確認。GPU実機と画面を使う描画テストは未実行。"
tags: [physics, gpu, directx12, rhi, compute, fluid, hlsl, standalone]
---

# PGB05・PGB06 — DirectX 12の独立実行環境と流体

- 親計画: [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md)
- 基準: `5efd75c7`（#694マージ後）
- 承認: 2027-01-02 06:40 JST、ユーザーの「PGB06までまとめて対応」の依頼。1つのPRで、コミットをIDごとに分けた。
- 契約: [PGB00](Raven_Physics_GPU_Backend_PGB00_Contract.md) の§3。
- 前のID: [PGB02〜PGB04](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md)

## 1. 使い方（Windowsだけ）

```cmake
set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
set(RAVEN_PHYSICS_ENABLE_GPU ON)
set(RAVEN_PHYSICS_ENABLE_GPU_DX12 ON)
add_subdirectory(<Raven> raven-physics)
target_link_libraries(<利用側> PRIVATE Raven::PhysicsGPUDX12)
```

```cpp
const auto context = Raven::DX12ComputeContext::Create();
const auto shaders = Raven::ph::LoadGPUSPHShaderBinaries(binaryDirectory, Raven::ph::GPUPhysicsShaderFormat::DirectX12Bytecode);
const Raven::ph::SPHExecution::GpuDevice device{context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt, shaders};
```

- ビルドにはWindows SDK（`dxc` を含む）が必要である。Vulkan SDK、GLFW、ウィンドウは不要。
- `RAVEN_PHYSICS_ENABLE_GPU_DX12` は既定がOFFで、Windows以外でONにするとCMakeが停止する。ONにすると `RAVEN_PHYSICS_BUILD_DX12_SHADERS` も既定でONになる。
- 動く例は `Root/Tests/PhysicsStandalone/ConsumerGPU` にある。

## 2. PGB05 — DirectX 12の独立実行環境

`DX12ComputeContext` を加えた。公開ヘッダーはDirectX 12の型を含まない。Raven本体と同じEncoderを使う。

| 項目 | 動作 |
| --- | --- |
| 必要なGPU | Feature Level 11_0、Shader Model 6.0 |
| GPUの選択 | 高性能の順。WARPは、明示して許可し、使えるGPUがない場合だけ使う |
| WARPの判別 | ソフトウェアの印に加え、Vendor ID `0x1414` とDevice ID `0x8c` も使う |
| 送信、計測、完了待ち、失敗、破棄 | [PGB03のVulkan](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md#3-pgb03--vulkanの独立実行環境)と同じ |
| Debug Layer | 明示して有効にする。プロセスで最初のDeviceより前に有効にする必要がある |

- **Deviceの共有:** DirectX 12は、プロセス内では同じGPUへ同じDeviceを返す。Deviceが失われた後は、そのGPUを使うすべてのContext、Encoder、Resourceを破棄してから作り直す。
- **喪失の検出:** Deviceの喪失は、命令やResourceの作成の失敗として先に現れる場合がある。`IsValid()` は、送信を待たずにDeviceの状態を確認する。
- **送信をまたぐ順序:** PGB00で挙げたとおり文書に記載がないため、命令リストの先頭でUAVのBarrierを入れる。
- **Bufferの状態:** 送信ごとにCOMMONへ戻る。Encoderは、送信の単位が変わると状態の記録をやり直す。

Encoder（`DX12Compute.cpp`）の変更は次のとおり。Raven本体のScene描画では、即時の記録は使わない。

- 呼んだ順に記録する方式と、計算1件ごと、計測の開始と終了の通知を加えた。既定の動作は変わらない。
- 間接実行の引数を、実行する命令でも保持する。準備の後に送信が入った場合は、状態の遷移もやり直す。
- 画像の一覧は所有しない参照に変えた。完了までの保持は、従来どおり記録したフレームが行う。
- まだ計算に使っていないBufferも読み戻せる。OpenGLとVulkanと同じ動作である。

## 3. PGB06 — DirectX 12での流体

- `GPUSPH.hlsl`（8段階、固定刻みと可変刻み）と `GPUGridFluid.hlsl`（2段階）を加えた。DXILは計20個になり、SPIR-Vと同じ対象がそろった。
- 計算式、段階の分け方、データの並びは `GPUSPH.comp`、`GPUGridFluid.comp` と同じである。並びはHLSLの先頭に定数としてまとめた。
- 比較用の近傍探索（Compact系）と計測用カウンターは含まない。計画の対象外である。
- **倍精度:** 可変刻みSPHは、単精度の範囲を超える速さと力の計算だけで倍精度を使う。HLSLには倍精度の平方根がないため、単精度の近似値を倍精度の乗算と加算で補正する。GLSLと同じく、倍精度に対応しないGPUでは `Unsupported` を返し、単精度だけの計算へは変えない。

### WARPで見つけて直した問題

どちらも、CIのWindows Server 2022にあるWARP（`d3d10warp.dll` 10.0.20348.5756）と、Windows SDKの `dxc` で起きた。GPU実機では確認していない。

- **倍精度の比較:** 倍精度の値を比べる命令を含むシェーダーを実行すると、Deviceが失われた。比較をなくすと正常に動いた。比較の前に、値を2の-80乗倍して単精度へ変換するようにした。
- **高速の粒子の衝突:** 格子の流体で、1回の移動量の上限に達した粒子が、衝突のときに止まった。最適化を無効にした変換では起きなかった。衝突の処理を移動のループの外へ出すと、基準と一致した。計算の内容は変えていない。`dxc` とWARPのどちらに原因があるかは確認していない。

### 片方だけの変更の検出

`scripts/check-gpu-shader-pairs.py` が、両方の言語にある7組のシェーダーのハッシュを記録と比べる。コメントと空白の違いは無視する。

- 片方だけを変えると失敗する。両方を変えた場合も、比較テストの後に `--record` で記録を更新するまで失敗する。
- `scripts/test-physics-standalone.py` から必ず実行されるため、既存のCIの全構成で働く。
- 計算が同じかどうかは判定しない。それは比較テストの役割である。

## 4. 確認結果

どれもCPUで動く実装での実行で、GPU実機ではない。許容差は [PGB04](Raven_Physics_GPU_Backend_PGB02_PGB04_Implementation.md#5-確認結果) と同じで、変えていない。

### CPUなどとの比較

| 計算と許容差 | Windows、WARP（DXIL） | Linux、llvmpipe（HLSLをSPIR-Vへ変換） | Linux、llvmpipe（GLSL） |
| --- | --- | --- | --- |
| 固定刻みSPHの位置、1e-5 m | 1.04e-7 | 5.96e-8 | 7.45e-8 |
| 固定刻みSPHの速度、1e-3 m/s | 1.06e-5 | 7.99e-6 | 6.79e-6 |
| 可変刻みSPHの位置、1e-5 m | 1.04e-7 | 7.45e-8 | 5.96e-8 |
| SPHの段階ごと（密度、圧力、力、速度）、相対誤差1e-5 | 3.16e-7 | 5.09e-7 | 5.09e-7 |
| 格子の流体の衝突、1e-4 | 1.77e-6 | 1.79e-7 | 1.79e-7 |
| SDFの距離 | 0 | 2.38e-7 | 2.38e-7 |
| Poissonの解 | 9.54e-7 | 9.54e-7 | 9.54e-7 |
| AMR拡散 | 4.89e-7 | 4.89e-7 | 4.89e-7 |

- SPH、Poisson、AMR拡散はCPUの計算、SDFの距離は形状の式と比べた。格子の流体の衝突はCPUの実装がないため、GLSLをOpenGL（llvmpipe）で実行した値を基準にした。
- SPHの誤差は実行ごとに少し変わる。表は、記録した出力の中の最大値である。
- Linuxでの確認は、`glslc` でHLSLを変換する使い捨ての手順で行った。`glslc` は `GetDimensions` の単位が異なるため、その1行だけを置き換えた。
- 段階ごとの比較、衝突、単精度の範囲を超える速さと力の3つは、このPRで加えたテストである。OpenGL、Vulkan、DirectX 12で同じものを実行する。

### 独立実行環境（WARP、Debug Layerあり）

`scripts/test-physics-standalone.py --gpu dx12` が、DebugとReleaseの両方で成功した（[実行結果](https://github.com/kou42/Raven/actions/runs/53212882359)）。Debug Layerの警告とエラーは、Deviceを意図して失わせる確認の間を除いて0件だった。この実行のDebugのジョブは、スクリプトの成功後に置いた使い捨てのログ出力のコマンドが失敗したため、失敗と表示されている。

- PGB03と同じ項目を、共通のテスト（`StandaloneContextTests.h`）で確認した。64件ごとの送信、計測中は送信しないこと、8件での待機、送信の失敗、Deviceの喪失、5秒の時間切れ、別のContextのResourceの拒否、Contextの破棄後の読み戻し、間接実行。
- `RemoveDevice()` でDeviceを実際に失わせ、CPUで計算を続けた後、同じプロセスで作り直したContextでGPUへ戻れた。
- checkoutの外のプロジェクトから、ウィンドウなしでSPHを実行できた。
- DXIL 20個の変換と読み込みに成功した。

### Raven本体の回帰

DirectX 12の計算テスト6件が、WARPのDebugで成功した（[実行結果](https://github.com/kou42/Raven/actions/runs/53204870243)のbaseline）。Poissonの誤差（5.24521e-06）、AMR拡散の誤差（6.33846e-07）、疎なSDFの球のタイル数（129）は、PGB01以降の記録と同じ。ソフトウェアのGPUを許可する使い捨てのビルドを使った。この実行の後、Encoderは変更していない。Releaseは実行していない。

### ほかの構成（Linux）

GPUなし（serial）、OpenGL、Vulkanの3構成が、Releaseで成功した。

### 常設のCI

PGB00の記録に従い、`physics-standalone.yml` に、WARPで動かすDirectX 12の構成（Release）を1件加えた。

## 5. 未確認

- GPU実機での実行と性能。WARPとllvmpipeはCPUで動くため、GPU実機の確認の代わりにはならない。
- 画面を使うScene描画の統合テスト。
- 倍精度に対応しないDirectX 12のGPU。能力を無効にした条件では、理由を返すことを確認した。
- GPUが応答しなくなった場合の、Windowsによる復旧。時間切れは、完了の通知を止めて起こした。
