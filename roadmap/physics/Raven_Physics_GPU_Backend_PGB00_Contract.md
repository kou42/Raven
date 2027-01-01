---
schema_version: 1
id: raven-physics-gpu-backend-pgb00-contract
title: "Raven Physics GPU Backend — PGB00 基準と契約"
category: physics
document_type: baseline
parent_id: raven-physics-gpu-backend
verification: partial
reviewed_at: "2027-01-02"
scope: "Vulkan / DirectX 12の独立実行環境について、実行の契約、必要な機能、既存テストの基準を決める。"
status_evidence: "Linux（Mesa llvmpipe）でVulkanの使い捨て試作と既存テスト5件、GitHub ActionsのWindows（WARP）でDirectX 12の既存テスト6件と送信の計測。GPU実機は未確認。製品コードの変更なし。"
tags: [physics, gpu, vulkan, directx12, baseline, contract]
---

# PGB00 — 基準と契約

- 親計画: [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md)
- 基準: `751828a7`（#691マージ後）
- 承認: 2027-01-02 00:34 JST、ユーザーの開始依頼。
- 範囲: 調査、使い捨ての計測、文書。**製品コードとテストは変えていない。**

## 1. 結論

1. 独立用の実行環境は、計算クラスから見て**即時実行**にする。使い捨ての試作で、既存の `GPUSPH` と `SPHExecution` を変えずにVulkanで動き、CPUと一致した（§4）。
2. 命令はためてから送る。**ためた命令が64 Dispatch以上になったとき、結果を確認したとき、明示したとき、終了するとき**にGPUへ送る（§3）。
3. WindowsのCIでは、WARPと `dxc` が使える。DirectX 12の動作確認をCIに入れられる（§5）。
4. 既存の計算のテストは、Vulkan（Linuxのソフトウェア描画）とDirectX 12（WARP）で成功した。**GPU実機では実行していない**（§7、§9）。
5. GPU統合テストのWindowsビルドが、現在のmasterで失敗する。PGB01の前に直す必要がある（§7）。

## 2. 調べて分かったこと

### 2.1 Encoderを共有するための変更点

`VulkanCompute.cpp` と `DX12Compute.cpp` は、そのままでは独立用に使えない。PGB01では、次の4点をContext側へ移す必要がある。

| 現在の実装 | 独立用で困ること |
| --- | --- |
| 記録中のフレーム（`m_ActiveFrame`）を、`QueueFrame` の実行中だけEncoderが持つ | `QueueFrame` を使わない `Dispatch` が失敗する |
| Resource作成は、命令の記録中を禁止する（`CanPrepare`） | 一つの計算を記録した後に、次の計算を準備できない |
| 読み戻し、完了、時刻の `Poll` は、状態を返すだけ | まだ送っていない命令の結果を待つと、終わらない |
| DirectX 12のBufferの状態は、フレームごとに初期化する | 送信ごとに初期化する必要がある |

### 2.2 実装上の注意

- **時刻の計測:** `MeasureGpuWork` は、開始時の命令リストを最後まで使う。試作では、途中で送信すると異常終了した。計測中は送信してはならない。
- **可変刻みSPH:** 1フレームの全体が1つの `MeasureGpuWork` に入る。今回の設定では113 Dispatchで、途中で分けられない。
- **VulkanのBuffer:** 計算用のBufferは、CPUから書けるメモリ（`HOST_VISIBLE` / `HOST_COHERENT`）に置かれる。GPU専用のメモリは選ばない。GPU実機での速度への影響は未計測。
- **Descriptor:** 直前と同じ組み合わせだけを再利用する。SPHは段階ごとに組み合わせが変わるため、試作ではDispatchごとに新しく作られた（可変刻み50フレームで5,650回）。

## 3. 契約

独立用の実行環境（以下「独立Context」）だけに適用する。Scene描画用の `QueueFrame` の契約は変えない。

| 項目 | 決定 |
| --- | --- |
| 実行方式 | `RecordsImmediately()` はtrue。`Dispatch`、`Barrier`、読み戻しの要求は、呼んだ順に命令リストへ記録する。`QueueFrame` はfalseを返す |
| 命令リスト | 最初の命令で自動的に始める。利用側の開始・終了の呼び出しは不要 |
| 送信の時点 | ①未送信の64 Dispatch以上 ②読み戻し、完了、時刻の `Poll` ③独立Contextの `Submit()` ④終了時 |
| 計測中 | `MeasureGpuWork` の間は送らない。終わった時点で①を判定する |
| 結果の確認 | `Poll` は待たない。未送信なら送ってから、現在の状態を返す |
| 同時に待てる送信 | 8件。超える場合は、次の命令を記録する前に最も古い1件を待つ。待ち時間の上限は5秒で、超えたら失敗とする |
| Resource作成 | 命令の記録中も許す。`CanPrepareResources()` は、Contextが有効ならtrue |
| 同期 | 同じResourceを続けて使うときの `Barrier` は、これまでどおり計算クラスの責任。送信をまたいでも同じ |
| Resourceの寿命 | 送った命令が完了するまで、独立Contextが参照を保持する |
| 失敗 | 送信の失敗、Deviceの喪失、待ち時間の超過で、独立Contextは無効になる。以後の作成と命令は失敗し、未完了の結果は `Failed` になる。同じContextは復帰しない。利用側が作り直す |
| CPUへの切り替え | 上の失敗を、既存の `SPHExecution` が `DispatchFailed` / `ReadbackFailed` として受け取る。固定刻みのAutoだけがCPUで計算し直す（PHS08と同じ） |
| 終了 | 未送信の命令を送り、完了を待つ。その後に残る結果は `Failed` になる |
| スレッド | 1つのContextは、1つのスレッドから使う |

### 数値の根拠

- **64 Dispatch:** DirectX 12の計測では、1件ずつ送ると2,000 Dispatchの合計が約150〜260 ms、50件ずつなら約25〜30 ms、500件ずつなら約21〜26 msだった（§5）。50件以上ではまとめても差が小さい。無制限にしないのは、Windowsが既定で2秒応答しないGPUの処理を止めるため（[TdrDelay](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/tdr-registry-keys)）。
- **8件:** 試作では、上限なしで最大251件が待ち状態になった。64件ずつの送信で上限を1、2、4、8にしても、合計時間は57〜60 msで、大きな差はなかった。この条件で同時に待った送信は最大4件で、8件の上限には達していない。
- **5秒:** `SPHExecution` の既定の待ち時間と同じ。

いずれも初期値であり、GPU実機での計測は含まない。PGB07で見直す。変える場合も、結果の正しさには影響しない。

## 4. Vulkanの試作（使い捨て）

既存の `VulkanCompute.cpp` の複製に、ウィンドウのない最小のContextを組み合わせた。シェーダーは既存の `GPUSPH.comp` をそのまま `glslc` で変換した。環境はUbuntu 24.04、Mesa llvmpipe（CPUで動くソフトウェア描画）、Vulkan 1.0の機能だけ。

| 条件 | VulkanとCPUの位置の最大差 | OpenGLとCPUの位置の最大差 |
| --- | --- | --- |
| PHS08のテストと同じ125粒子、固定刻み20回 | 7.5e-8 m | 8.9e-8 m |
| 同じ粒子、可変刻み20フレーム | 7.5e-8 m | 8.9e-8 m |
| 箱の中の512粒子、固定刻み50回 | 5.3e-3〜7.3e-3 m | 5.1e-3 m |
| 箱の中の512粒子、可変刻み50フレーム | 1.4e-2〜1.5e-2 m | 4.1e-2 m |
| 箱の中の4,096粒子、固定刻み50回 | 1.1e-2 m | 1.1e-2 m |

- PHS08の許容差（1e-5 m）を、同じ条件で満たした。
- 箱の条件の差は、既存のOpenGLにもある。差が広がる原因は調べていない。PGB04のテストには、PHS08と同じ条件を使う。
- 記録の途中で別のSPHを準備し、交互に進めても、両方がCPUと一致した（最大7.5e-8 m）。
- Vulkanの検証レイヤーの警告とエラーは0件。

GPU実機では試していない。

## 5. WindowsのCIの環境

2027-01-02に、GitHubのWindows環境で使い捨ての処理を実行した（[実行結果](https://github.com/kou42/Raven/actions/runs/53162203781)）。

| 項目 | windows-2022 | windows-2025 |
| --- | --- | --- |
| WARPでのDeviceの作成 | 成功（ウィンドウなし） | 成功（ウィンドウなし） |
| Feature Level / Shader Model | 12_1 / 6.2 | 12_1 / 6.8 |
| 倍精度 | 対応 | 対応 |
| `dxc` | Windows SDKに含まれる（最新は1.9.2602.17） | 同左 |
| Debug Layer | 使える | 使える |
| `glslc` | ない。既存の `bootstrap-windows-build.ps1 -InstallVulkanSdk` で約20秒で入る | 未確認 |
| VulkanのGPU | 未確認 | 未確認 |

- HLSLを `dxc` でShader Model 6.0へ変換し、WARPで2,000 Dispatchを実行した。送信の単位を1、5、50、500、2,000件に変えても、すべて正しい結果だった。
- Direct QueueとCompute Queueの時間に、送信をまとめた場合の大きな差はなかった。
- **GPUの判別:** CIには「Microsoft Basic Render Driver」が2つあり、1つはソフトウェアの印（`DXGI_ADAPTER_FLAG_SOFTWARE`）が付いていない。Microsoftの[説明](https://learn.microsoft.com/windows/win32/direct3ddxgi/d3d10-graphics-programming-guide-dxgi)とも一致する。現在の `DX12Adapter` はこの印だけで除外するため、これを実機のGPUとして選ぶ。

## 6. 必要な機能

| 項目 | Vulkan | DirectX 12 |
| --- | --- | --- |
| 最低の版 | Vulkan 1.0 | Feature Level 11_0、Shader Model 6.0 |
| 拡張 | なし。デバッグ時だけ検証用の拡張 | なし |
| Queue | 計算に対応する最初のQueue。描画への対応は問わない | Direct Queue。既存のEncoderが描画用のResourceの状態も扱うため |
| 任意の機能 | `shaderFloat64`。対応するGPUでだけ有効にする | 倍精度。対応を確認してから使う |
| ないとき | 可変刻みSPHだけを `Unsupported` にする | 同左 |
| GPUの選択 | 単体GPU、内蔵GPUの順。CPUで動くDeviceは、明示したときだけ | 性能の高い順。WARPは、明示したときだけ。印に加えてVendorId `0x1414` / DeviceId `0x8c` でも判別する |
| ビルド | Vulkan SDK（ヘッダー、ローダー、`glslc`） | Windows SDK（`dxc` を含む） |

## 7. 既存の統合テストの基準

対象は、PHS08で外部へ公開した計算のうち、Vulkan / DirectX 12の経路がある5件。

| テスト | Vulkan（Linux、llvmpipe） | DirectX 12（WARP、Release） | DirectX 12（WARP、Debug） |
| --- | --- | --- | --- |
| 密なSDF | 成功、0.23秒 | 成功、0.19秒 | 成功、1.57秒 |
| 疎なSDF | 成功、0.30秒 | 成功、1.20秒 | 成功、5.09秒 |
| 集計 | 成功、0.20秒 | 成功、0.22秒 | 成功、0.41秒 |
| Poisson | 成功、0.13秒 | 成功、0.16秒 | 成功、0.24秒 |
| AMR拡散 | 成功、0.07秒 | 成功、0.10秒 | 成功、0.15秒 |
| Encoderの基本動作（`--dx12-compute`） | 未実行 | 未確認（下記） | 成功、1.33秒 |

- **Vulkan:** テストと描画用Contextは既存のコードを使い、ウィンドウの生成だけを使い捨ての実装に置き換えた。検証レイヤーと同期の検証を有効にし、検出は0件。時間はテスト関数の中だけ。
- **DirectX 12:** ソフトウェアのGPUを除外する条件を外した使い捨てのビルドで、WARPを使った。時間はプロセスの起動から終了まで。Debug Layerの検出結果は、ログから確認できなかった。
- **実行結果:** [Release](https://github.com/kou42/Raven/actions/runs/53162203781)、[Debug](https://github.com/kou42/Raven/actions/runs/53164885877)。Releaseの基本動作テストは、計測用のスクリプトが必要なシェーダーを作っておらず失敗した。シェーダーを加えたDebugでは成功した。Releaseでは再実行していない。

ソフトウェアによる実行の時間は、GPU実機の性能を示さない。

### 見つかった既存の問題

`Root/Tests/UIFontTextureGPUIntegrationTests.cpp:2390` で、引数と同じ名前の変数 `source` を宣言しているため、**GPU統合テストのWindowsビルドが失敗する**（C2082）。通常のWindows BuildのCIはこのテストをビルドしないため、検出されていない。§7のDirectX 12の計測では、変数名を変えた使い捨てのコピーを使った。修正はこのPRに含めていない。

## 8. 計画への反映

- **PGB01:** §2.1の4点を作業に加える。着手前に、§7のビルドエラーを直す。
- **PGB03 / PGB05:** §3の契約をテストにする。計測中の送信、記録中のResource作成、`Poll` による送信、上限を超えた送信、Device喪失を含める。
- **PGB05:** 送信をまたぐUAVの順序は、Microsoftの[Resource Barrierの説明](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)に記載がない。命令リストの先頭で必要なBarrierを明示する。
- **PGB05 / PGB06:** WARPを使ったテストをCIに加える。
- **PGB07:** §3の数値と、VulkanのBufferの置き場所を、GPU実機で見直す。

## 9. 未確認

- GPU実機でのVulkan / DirectX 12の既存テストと、送信の単位の計測。
- Vulkanの試作は、SPHだけを実行した。格子の流体、SDF、Poisson、集計、AMRは、試作のContextでは実行していない。
- 即時実行の方式は、DirectX 12のEncoderでは試していない。送信の単位は、単純な計算で測った。
- §3の待ち時間の超過とDeviceの喪失。
- WindowsのCIでのVulkanの実行。
- DirectX 12のDebug Layerの検出結果。
- 箱の条件で、GPUとCPUの差が広がる原因。
