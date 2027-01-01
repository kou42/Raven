---
schema_version: 1
id: raven-physics-standalone-phs03-implementation
title: "Raven Physics Standalone — PHS03 Field / Grid / SDFのCPU・GPU分離"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "SDFの格子・距離評価・疎Snapshotの照会をRHIから分離し、格子熱・電磁気・格子間転送・静的SDF衝突とともにCPUライブラリから利用可能にする。"
status_evidence: "Linux GCC 13.3 Debug/Release × Jobs/Serial 各8 CTest＋外部Consumer、混合2構成Release、依存監査、ASan/UBSan、分割前後のチェックサム一致。Windows CI・GPU実機・Scene回帰は未確認。"
tags: [physics, standalone, cpu, sdf, field, grid]
---

# PHS03 — Field / Grid / SDFのCPU型・GPU資源分離

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [master a4388cd1](https://github.com/kou42/Raven/commit/a4388cd1)、[#683](https://github.com/kou42/Raven/pull/683) マージ後。2027-01-01、ユーザーからPHS03着手の明示的依頼を受領。
- 対象外: PHS04以降、PHS01の追加候補24 cpp（57 cpp構成）、GPUターゲット（PHS08）、install/export（PHS09）、ShaderとRHIの変更。

## 1. 分割

| ファイル（Physics/Field） | 内容 | RHI依存 |
| --- | --- | --- |
| `DenseSDFGrid.{h,cpp}`（新規） | 格子情報、セル中心、セル数と上限、距離view、法線 | なし |
| `DenseSDFSource.{h,cpp}`（新規） | 球・閉メッシュ・符号なしメッシュの入力検証と距離評価 | なし |
| `SparseSDFSnapshot.{h,cpp}`（新規） | 疎タイルの照会・補間・失敗理由 | なし |
| `DenseSDF.{h,cpp}` | `DenseSDFGenerator`（GPU生成）と従来includeの互換入口 | あり |
| `SparseSDF.{h,cpp}` | `SparseSDFUpdater`（GPU更新）と従来includeの互換入口 | あり |

`GridTemperatureField.h`、`GridElectromagnetism.h`、`ConservativeGridTransfer.h`、`StaticSDFCollider.cpp` はCPUヘッダーを直接includeする。関数本体は移動だけで、計算式・判定・許容値の変更はない。

- **型:** `DenseSDFGrid::Size` とセル番号は `numerical::GridIndex`。`RHIComputeExtent` と同じ `std::array<std::uint32_t, 3>` なので、既存呼出側の型とメモリ配置は変わらない。型が分かれた場合は `DenseSDF.h` の `static_assert` がコンパイル時に検出する。
- **上限:** CPU格子のセル数にも、従来の32-bit byte offset上限（float換算で2^30 - 1セル）を残した。CPUだけの用途でも上限は同じ。
- **Snapshotの作成:** `SparseSDFSnapshot` の世代とタイルを確定できるのは引き続き `SparseSDFUpdater` だけ。CPUライブラリには疎Snapshotを作成する入口がなく、外部入力のCPU評価には `DenseSDFSource` と `DenseSDFGrid` を使う。

## 2. ライブラリの範囲

`Raven::PhysicsCPU` へ次の7 cppを追加した: `Field/DenseSDFGrid`、`Field/DenseSDFSource`、`Field/SparseSDFSnapshot`、`Collision/StaticSDFCollider`、`Coupling/ConservativeGridTransfer`、`Electromagnetism/GridElectromagnetism`、`Thermal/GridTemperatureField`。

| Jobs | Heap | PHS02 | PHS03 |
| --- | --- | ---: | ---: |
| ON | ON | 33 | 40 |
| ON | OFF | 32 | 39 |
| OFF | ON | 26 | 33 |
| OFF | OFF | 25 | 32 |

`scripts/test-physics-standalone.py` は、PHS00の33件の基準とPHS03の7件を分けて照合する。MSBuildでは新規3 cppを従来どおり `Raven.Runtime` が所有し、Items.props、filters、`structure.txt` を更新した。

## 3. 検証

Ubuntu 24.04 x86-64 / GCC 13.3.0 / CMake 3.28.3。

| 構成 | Root CTest | 別Consumer | 実依存数 | Scene / Renderer / RHI |
| --- | ---: | ---: | ---: | ---: |
| Jobs/Heap Debug・Release | 各8/8 | 各1/1 | 151 | 0 |
| Serial/標準 Debug・Release | 各8/8 | 各1/1 | 123 | 0 |
| Jobs/標準 Release | 8/8 | 1/1 | 149 | 0 |
| Serial/Heap Release | 8/8 | 1/1 | 125 | 0 |

公開ヘッダーの単独includeは29件（8件追加）。上記6ビルドの警告は0件。

追加したテスト:
- `PhysicsStandalonePHS03`: CPUヘッダーと製品archiveだけで、球とメッシュの解析距離、向きの反転、無効入力、法線、格子上限、静的SDF接触、熱エネルギー保存、格子間転送の積分保存、SDFで材料を分けた直列導体の電流を確認。
- `PhysicsStandaloneSDFCompatibility`: 従来の `SparseSDF.h` だけをincludeし、テスト用Encoderで密・疎の生成、差分更新、世代、取消しを確認。EncoderはCPU評価を返すため、Shaderや実機との一致は示さない。
- 外部Consumerに、自前の格子と球からSDFを評価する例を追加。

追加の確認:
- **分割前後の一致:** 互換テストを基準コミットのソースでもビルドし、距離・照会結果のビット列のチェックサムが一致（`c3fbf558a49165d5`）。
- **ASan/UBSan:** 新規テスト2件で指摘なし。
- **既存の利用側:** 変更ヘッダーへ到達する既存56 cppのClang 構文チェックは49件成功。残る7件は基準コミットでも同じエラー（GLFW/GLAD/DXGIヘッダーなし、既存の入れ子型エラー）で失敗する。
- **既存回帰:** NumericalGrid、GridDifferential、LinearSolver、MacFluid、AdaptiveGrid、ThermalConservation、ThermalExchangeの各self-testと、GridThermalのうちSceneを使わない4項目（断熱拡散の収束、セル配置、移流と熱源、安定限界）が成功。
- **静的include到達:** 製品ファイルから到達するRendererファイルは86件から75件に減少。

## 4. 未検証・残課題

- **Windows:** MSVCのビルドはPRのCIで確認する。CIは既存self-testを実行しない。
- **GPU:** OpenGL / DirectX 12 / VulkanのSDF統合テストは実機で未実行。Shader、入力レイアウト、RHIのコードは変更していない。CPU評価とGPU生成値の差も今回は測定していない。
- **Scene:** `RunGridThermalSelfTests`、`RunElectromagneticGridSelfTests`、`RunPhysicsCollisionSelfTests` はSceneを必要とし、Linuxでは全体を実行できていない。
- **性能:** 測定していない。関数本体は同じだが、翻訳単位が分かれたことによる最適化の差は確認していない。
- PHS04Aの開始には別途承認を得る。
