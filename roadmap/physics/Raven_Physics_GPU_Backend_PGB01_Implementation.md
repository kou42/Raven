---
schema_version: 1
id: raven-physics-gpu-backend-pgb01-implementation
title: "Raven Physics GPU Backend — PGB01 計算EncoderとScene描画用Contextの分離"
category: physics
document_type: implementation-record
parent_id: raven-physics-gpu-backend
verification: partial
reviewed_at: "2027-01-02"
scope: "Vulkan / DirectX 12の計算Encoderを、Scene描画用Contextから切り離す。Raven本体の動作は変えない。"
status_evidence: "Linux（Mesa llvmpipe）で変更前後のVulkanテスト5件と検証レイヤー、GitHub ActionsのWindows（WARP、Debug・Release）で変更後のDirectX 12テスト6件。GPU実機と画面を使う描画テストは未実行。"
tags: [physics, gpu, vulkan, directx12, rhi, compute]
---

# PGB01 — 計算EncoderとScene描画用Contextの分離

- 親計画: [Raven Physics GPU Backend](Raven_Physics_GPU_Backend_Roadmap.md)
- 基準: `c04fbf47`（#692マージ後）
- 承認: 2027-01-02 04:25 JST、ユーザーの「修正とPGB01の対応開始」の依頼。
- 契約: [PGB00](Raven_Physics_GPU_Backend_PGB00_Contract.md) の§2.1と§3。

## 1. 変更内容

### ビルドエラーの修正

`Root/Tests/UIFontTextureGPUIntegrationTests.cpp` の変数 `source` を `copySource` に変えた。引数と同じ名前だったため、GPU統合テストのWindowsビルドが失敗していた（C2082）。テストの内容は変えていない。

### Encoderの記録先

`VulkanCompute.h` と `DX12Compute.h` を追加し、Encoderが記録先に求める機能を `VulkanComputeHost` / `DX12ComputeHost`（以下Host）にまとめた。`VulkanSceneContext` と `DX12SceneContext` がHostを実装する。Encoderは、描画用のContextのヘッダーを読み込まない。

PGB00 §2.1の4点は、次のように移した。

| 項目 | Hostの入口 | Scene描画での動作 |
| --- | --- | --- |
| 記録中のフレーム | `GetImmediateComputeFrame()` | `nullptr`。これまでどおり `QueueFrame` の中だけで記録する |
| Resource作成の可否 | `CanPrepareComputeResources()` | 命令の記録中は作成を禁止する |
| 結果の確認 | `RHIComputeProgress::Advance()`。読み戻し、完了、時刻の `Poll` が、未完了の間だけ呼ぶ | 呼ばない。`BeginFrame` が完了を回収する |
| DirectX 12のBufferの状態 | Hostの入口はない。記録するフレームが変わると、Encoderが初期化する | これまでどおりフレームごとに初期化する |

- `RHIComputeProgress` は、フレーム（`RHIExplicitComputeFrame`）を作るときに渡す。結果はこれを弱い参照で持ち、Contextが先に破棄されても触れない。
- フレームの完了通知、Resourceの保持と解放の順序、計算の予約の条件は変えていない。
- 公開ヘッダー `RHICompute.h` は変えていない。

## 2. 確認結果

既存の計算のテストは、変更後もすべて成功した。

| テスト | Vulkan（Linux、llvmpipe） | DirectX 12（WARP、Release） | DirectX 12（WARP、Debug） |
| --- | --- | --- | --- |
| 密なSDF | 成功、0.20秒 | 成功、0.18秒 | 成功、2.10秒 |
| 疎なSDF | 成功、0.28秒 | 成功、1.21秒 | 成功、6.66秒 |
| 集計 | 成功、0.18秒 | 成功、0.26秒 | 成功、0.47秒 |
| Poisson | 成功、0.14秒 | 成功、0.16秒 | 成功、0.23秒 |
| AMR拡散 | 成功、0.07秒 | 成功、0.11秒 | 成功、0.15秒 |
| Encoderの基本動作（`--dx12-compute`） | 対象外 | 成功、0.56秒 | 成功、1.26秒 |

- **Vulkan:** 変更前と変更後を同じ環境で続けて実行した。出力の違いは時間だけだった。検証レイヤーと同期の検証を有効にし、検出は0件。OpenGLの同じ5件も変更後に成功した。
- **DirectX 12:** 変更前の値はPGB00 §7で計測した。Poissonの誤差（5.24521e-06）、AMR拡散の誤差（6.33846e-07）、疎なSDFの球のタイル数（129）と範囲内のセル数（1779）は、変更前と同じ。
- **DirectX 12の条件:** ソフトウェアのGPUを除外する条件を外した使い捨てのビルドを使った（[実行結果](https://github.com/kou42/Raven/actions/runs/53187982253)）。Debug Layerの検出結果は、ログから確認できなかった。このビルドで、GPU統合テストのWindowsビルドが直ったことも確認した。
- **依存:** コンパイラが出力した依存ファイルの一覧で、両方のEncoderにScene描画用のヘッダーが含まれないことを確認した。

ソフトウェアによる実行の時間は、GPU実機の性能を示さない。

### 描画を持たないHostでの確認（使い捨て）

Hostの入口だけで、描画なしの実行に足りるかを確認した。ウィンドウのない最小のVulkan Contextに `VulkanComputeHost` を実装し、`VulkanCompute.cpp` の複製と組み合わせてSPHを実行した。複製への変更は、`RecordsImmediately()` をtrueにすることと、シェーダーをその場で変換することの2点である。

| 条件 | VulkanとCPUの位置の最大差 |
| --- | --- |
| PHS08のテストと同じ125粒子、固定刻み20回 | 7.5e-8 m |
| 同じ粒子、可変刻み20フレーム | 7.5e-8 m |
| 箱の中の512粒子、固定刻み50回 | 5.7e-3〜7.7e-3 m |
| 箱の中の512粒子、可変刻み50フレーム | 1.5e-2 m |
| 箱の中の4,096粒子、固定刻み50回 | 1.1e-2 m |

- PHS08の許容差（1e-5 m）を、同じ条件で満たした。箱の条件の差はPGB00でも出ており、原因は調べていない。
- 記録の途中で別のSPHを準備し、交互に進めても、両方がCPUと一致した。検証レイヤーの検出は0件。
- 命令は、結果を確認した時点でまとめて送った。64 Dispatchごとの送信は試していない。

## 3. PGB03 / PGB05へ残すこと

次は、即時実行の契約（PGB00 §3）に必要だが、このPRには含めていない。

- `RecordsImmediately()` をtrueにする入口。現在のEncoderは常にfalseを返す。
- 64 Dispatchごとの送信に必要な、Dispatch数の通知。
- `MeasureGpuWork` の間に送信しないための、計測の開始と終了の通知。
- Textureとして読む前の同期を待つStorage Image（`m_StorageImages`）の一覧を、`QueueFrame` を使わない場合に空にする時点。

## 4. 未確認

- GPU実機でのVulkan / DirectX 12の実行。
- 画面を使うScene描画の統合テスト。LinuxとCIで実行したのは、計算のテストだけである。
- `GetImmediateComputeFrame()` を使うDirectX 12の実行。
