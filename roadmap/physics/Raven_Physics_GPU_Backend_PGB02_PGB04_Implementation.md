---
schema_version: 1
id: raven-physics-gpu-backend-pgb02-pgb04-implementation
title: "Raven Physics GPU Backend — PGB02〜PGB04 シェーダーの供給とVulkanの独立実行環境"
category: physics
document_type: implementation-record
parent_id: raven-physics-gpu-backend
verification: partial
reviewed_at: "2027-01-02"
scope: "コンパイル済みシェーダーのビルドと読み込み、ウィンドウを使わないVulkanの計算Context、Vulkanでの流体の計算。"
status_evidence: "Linux（Mesa llvmpipe）とWindows（SwiftShader）で、CPUとの比較、失敗の注入、検証レイヤー。DXILの変換はWindowsで確認。Raven本体の計算テストはVulkan、OpenGL、DirectX 12（WARP）で確認。GPU実機と画面を使う描画テストは未実行。"
tags: [physics, gpu, vulkan, directx12, rhi, compute, fluid, standalone]
---

# PGB02〜PGB04 — シェーダーの供給とVulkanの独立実行環境

- 親計画: [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md)
- 基準: `77c4c9ea`（#693マージ後）
- 承認: 2027-01-02 05:24 JST、ユーザーの「PGB04までまとめて対応」の依頼。1つのPRで、コミットをIDごとに分けた。
- 契約: [PGB00](Raven_Physics_GPU_Backend_PGB00_Contract.md) の§3。
- 前のID: [PGB01](Raven_Physics_GPU_Backend_PGB01_Implementation.md)。その§3で残した4点は、PGB03で対応した。

## 1. 使い方

```cmake
set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
set(RAVEN_PHYSICS_ENABLE_GPU ON)
set(RAVEN_PHYSICS_ENABLE_GPU_VULKAN ON)
add_subdirectory(<Raven> raven-physics)
target_link_libraries(<利用側> PRIVATE Raven::PhysicsGPUVulkan)
```

```cpp
const auto context = Raven::VulkanComputeContext::Create();
const auto shaders = Raven::ph::LoadGPUSPHShaderBinaries(binaryDirectory, Raven::ph::GPUPhysicsShaderFormat::VulkanSpirv);
const Raven::ph::SPHExecution::GpuDevice device{context->CreateCommandEncoder(), context->GetCapabilities(), {}, std::nullopt, shaders};
```

- ビルドにはVulkan SDK（ヘッダー、Loader、`glslc`）が必要である。GLFWとウィンドウは不要。
- 動く例は `Root/Tests/PhysicsStandalone/ConsumerGPU` にある。
- CMakeのオプションは、すべて既定がOFFである。

| オプション | 内容 |
| --- | --- |
| `RAVEN_PHYSICS_ENABLE_GPU_VULKAN` | `Raven::PhysicsGPUVulkan` を作る |
| `RAVEN_PHYSICS_BUILD_VULKAN_SHADERS` | SPIR-Vを作る。上のオプションをONにすると、既定でONになる |
| `RAVEN_PHYSICS_BUILD_DX12_SHADERS` | DXILを作る（`dxc` が必要）。流体は含まない |
| `RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY` | 出力先。既定はビルドフォルダの中 |

## 2. PGB02 — シェーダーのビルドと供給

- **対象の一覧:** `cmake/RavenPhysicsGPUShaders.cmake` の1か所に置いた。SPIR-Vは20個（密・疎なSDF、Poisson、集計、AMR拡散、格子の流体2個、固定刻みSPH 5個、可変刻みSPH 8個）、DXILは流体を除く5個である。
- **作り直し:** シェーダー、`.inc`、一覧のどれかが変わると作り直す。
- **読み込み:** `LoadGPUPhysicsShaderBinary()` と `LoadGPUSPHShaderBinaries()` を加えた。OpenGLの入口は変えていない。
- **拒否するファイル:** 存在しない、途中で切れている、別のBackendの形式。
- **古いファイルの拒否:** ビルドは、変換に使ったソースの写し（`.source`）を隣に置く。シェーダーのソースのフォルダを渡すと、写しと現在のソースを比べ、違えば読まない。渡さなければ比べない。
- **SPH:** 段階ごとのバイナリを `GpuDevice::m_ShaderBinaries` で渡せる。近傍探索の比較用の方式と計測用カウンターは、文字列のシェーダーだけで使える。

## 3. PGB03 — Vulkanの独立実行環境

`VulkanComputeContext` を加えた。公開ヘッダーはVulkanの型を含まない。Raven本体と同じEncoderを使い、Raven本体の初期化は変えていない。

| 項目 | 動作 |
| --- | --- |
| 必要なGPU | Vulkan 1.0、計算に対応するQueue。描画の対応と拡張は不要 |
| GPUの選択 | 単体、内蔵、その他の順。CPUで動くDeviceは、明示して許可した場合だけ使う |
| 送信の時点 | 未送信の計算が64件になったとき、結果を確認したとき、`Submit()`、破棄 |
| 計測中 | `MeasureGpuWork` の間は送信しない |
| 完了待ちの上限 | 8件。超える場合は最も古いものを最大5秒待つ |
| 失敗 | 送信の失敗、Deviceの喪失、時間切れでContextは無効になり、未完了の結果は `Failed` になる。作り直して続ける |
| 破棄 | 送信して完了を待つ。EncoderとResourceは、Contextより後に破棄してもよい |

Encoderは `VulkanComputeDevice`（Deviceとその所有者）だけに依存するようにした。描画できないQueueでは、描画のStageを使わない。

### 見つけて直した問題

- **読み戻し先の早すぎる解放:** 完了を確認できないフレームは、使用中のResourceを残す一方で、読み戻し先のBufferを先に解放していた。GPUが実行中のままPollが失敗する条件のテストで、解放済みのメモリへの書き込みにより異常終了した。フレームの破棄まで残すようにした。Scene描画も同じコード（`RHIExplicitComputeFrame`）を使う。
- **間接実行の引数の保持:** 引数を準備した後に送信が入ると、引数のBufferが次の命令の完了まで保持されなかった。間接実行の命令でも保持するようにした。Scene描画では、準備と実行が必ず同じフレームに入るため、この条件は起きない。

## 4. PGB04 — Vulkanでの流体

- 固定刻みと可変刻みのSPH、格子の流体を、シェーダーと計算の変更なしで独立用Contextから実行できる。
- **倍精度:** 可変刻みは、倍精度に対応するGPUだけで使う。対応しない場合は `Unsupported` を返し、`Auto` はCPUで始める。単精度だけの計算への変更はしていない。
- **Raven本体のVulkan:** `VulkanDevice` が倍精度を有効にしていないため、可変刻みは使えない。
- **CPUへの切り替え:** PHS08と同じ規則である。

## 5. 確認結果

OpenGLとVulkanの比較を同じテスト（`GPUBackendComparison.cpp`）にまとめ、許容差も同じにした。

### CPUとの比較

どれもソフトウェアによる実行で、GPU実機ではない。

| 計算と許容差 | Linux、llvmpipe（倍精度あり） | Windows、SwiftShader（倍精度なし） |
| --- | --- | --- |
| 固定刻みSPHの位置、1e-5 m | 7.45e-8 | 8.94e-8 |
| 固定刻みSPHの速度、1e-3 m/s | 8.82e-6 | 7.63e-6 |
| 可変刻みSPHの位置、1e-5 m | 8.94e-8 | 比較なし。理由を返すことを確認 |
| SDFの距離 | 2.38e-7 | 0 |
| Poissonの解 | 9.54e-7 | 9.54e-7 |
| AMR拡散 | 4.89e-7 | 4.89e-7 |
| 格子の流体の自由落下、近傍格子の外へ出た粒子 | 成功 | 成功 |

- 同じ実行の中でContextを作り直し、2回とも成功した。検証レイヤーの警告とエラーは0件。Linuxでは同期の検証も有効にした。
- SPHの誤差は実行ごとに少し変わる。表は、記録した出力の中の最大値である。
- Windowsでは、CIのEdgeに付属するSwiftShaderを登録した使い捨ての手順で、DebugとReleaseの両方を実行した（[実行結果](https://github.com/kou42/Raven/actions/runs/53197452207)）。

### シェーダー

- SPIR-V 20個はLinuxとWindowsの両方、DXIL 5個はWindowsで、変換と読み込みに成功した。DXILは、Vulkan SDKのない設定で、Windows SDKの `dxc` を使った。
- 存在しない、途中で切れた、別の形式、ソースと合わないファイルの拒否を、GPUを使わないテスト（`PhysicsStandalonePGB02`）で確認した。

### Raven本体の回帰

- **Vulkan / OpenGL（Linux、llvmpipe）:** 密・疎なSDF、集計、Poisson、AMR拡散の各5件が、変更前後とも成功した。Vulkanの検証レイヤーの検出は0件。
- **DirectX 12（WindowsのCI、WARP、Debug）:** 計算のテスト6件が成功した。Poissonの誤差（5.24521e-06）、AMR拡散の誤差（6.33846e-07）、疎なSDFの球のタイル数（129）は、PGB01の記録と同じ。PGB01と同じく、ソフトウェアのGPUを許可する使い捨てのビルドを使った（上と同じ実行）。Releaseは実行していない。

### 失敗と所有関係

次は `PhysicsStandalonePGB03Vulkan` で確認した。失敗は、テストの実行ファイルがVulkanの関数を置き換えて起こす。

- 送信の失敗、送信時と確認時のDeviceの喪失、待機の時間切れ、段階の欠けたシェーダー。`Auto` は最後の確定状態からCPUで計算し直し、作り直したContextでGPUへ戻れた。
- 64件ごとの送信、計測中は送信しないこと、8件での待機、記録中の別の計算の準備。
- 別のContextのResourceの拒否、Contextの破棄後の読み戻し、作り直し。

### 構成ごとの確認（Linux）

`scripts/test-physics-standalone.py` で、GPUなし（serial）、Backendなし（neutral）、OpenGL、Vulkanの4構成が成功した。

- GPUなし、Backendなし、OpenGLの構成は、Vulkan SDKとシェーダーのコンパイラを探さない（CMakeのCacheで確認）。
- Vulkanの構成の実行ファイルは、GLFW、X11、OpenGLのライブラリを必要としない（`readelf` で確認）。画面のない環境で成功した。

## 6. 未確認

- GPU実機での実行と性能。
- 画面を使うScene描画の統合テスト。
- 描画に対応しないQueueだけを持つGPU。
- 箱の中の512粒子と4,096粒子で、PGB00とPGB01が記録したCPUとの差の原因。
- 常設のCIへのVulkanの追加は、PGB08の範囲として残した。
