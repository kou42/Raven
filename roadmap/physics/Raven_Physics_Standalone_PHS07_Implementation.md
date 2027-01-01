---
schema_version: 1
id: raven-physics-standalone-phs07-implementation
title: "Raven Physics Standalone — PHS07 連成・固定Step・保存診断の独立統合"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "流体と剛体の連成、剛体の接触による熱伝導、固定Step、保存量の収支を、Sceneなしで使えるようにする。"
status_evidence: "Linux GCC 13.3でJobs/HeapのDebug・Release、Serial/標準、Jobs/標準、Serial/HeapのRelease各20 CTest＋外部Consumer、依存監査、ASan/UBSan、変更前後のScene経路240ステップ×4場面のビット一致、既存自己テスト16件、Scene Rewind 751項目。Windowsは未実行。"
tags: [physics, standalone, cpu, coupling, fluid, rigid-body, thermal, conservation]
---

# PHS07 — 連成・固定Step・保存診断の独立統合

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [#688](https://github.com/kou42/Raven/pull/688) マージ後の `fe7a4b71`。
- 承認: 2027-01-01 23:02 JST、ユーザーからPHS07の対応の依頼を受領。
- 対象外: GPU（PHS08）、配布（PHS09）、計算式と既定値の変更。

## 1. 採用した範囲

| 連成 | 採用 | 理由または対応範囲 |
| --- | --- | --- |
| 流体 ↔ 剛体 | 採用 | 粒子の流体と、球・箱のStatic / Dynamic剛体 |
| 剛体の接触による熱伝導 | 採用 | 触れている2つの剛体の間 |
| 柔体 ↔ 剛体 | 見送り | 応答の計算が `PhysicsSimulationWorld.cpp` にあり、SceneのEntityを直接読み書きする |
| 格子の流体 ↔ 熱 | 見送り | `GridThermalCoupling` が `GPUGridFluid` に依存する |
| 流体とSDF・Plane・Capsule・StaticMesh・Kinematicの剛体 | 見送り | 既存の連成も対応していない、またはSceneのComponentに依存する |

`SimulationWorld` は柔体と連続体を進めない。`SoftBodySolver` と `ContinuumWorld` を単独で使う。

## 2. 構成

| Sceneを使わない入口（新規） | Scene側 | 内容 |
| --- | --- | --- |
| `Standalone/SimulationWorld` | `PhysicsSimulationWorld` | 固定Stepの順序、時刻、失敗の扱い |
| `Coupling/FluidRigidBodyWorldCoupling` | `FluidRigidBodyCoupling`、`FluidStaticColliderCoupling` | 流体と剛体の連成 |
| `Coupling/FluidRigidBodyKernel` | 同上（同じ計算を使う） | 粒子と剛体の1組の応答 |
| `Coupling/RigidThermalContact` | `ThermalSystem`（同じ計算を使う） | 接触点の数から熱接触を作る |
| `RigidBody/RigidBodyObservation` | `RigidBodyConservation` | 質量、運動量、角運動量、運動エネルギーの観測 |
| `Coupling/FluidRigidBodyExchange`（Scene依存を除去） | `Coupling/SceneRigidBodyImpulse`（新規） | 交換の記録と台帳への移動 |

既存の `PhysicsSimulationWorld` は分割していない。Sceneからの収集と、Scene専用の柔体・連続体・天体の処理を一緒に持つためである。

### 1 Stepの順序

Scene側と同じ順序で、採用した段階だけを進める。

1. 剛体。利用側が事前に加えた外力を含む。
2. 登録した順に、すべての流体。
3. 流体ごとに、Staticの剛体、Dynamicの剛体との交換。剛体は速度だけが変わり、位置は次のStepで動く。
4. 1で検出した剛体の接触を熱接触へ変え、熱を進める。作った熱接触はこのStepだけで外す。

### 契約

- **時刻:** `Step` は1回だけ進める。`Advance` は経過時間をためて固定Stepへ分ける。上限を超えた整数Step分の時間は破棄し、その量を返す。端数は残す。
- **二重適用:** 同じ参加者と、同じ粒子配列を使う別の参加者は登録できない。Step中の再入と登録の変更は拒否する。参加者が剛体を別に進めると `UnexpectedRigidStep` になる。
- **途中の失敗:** 剛体を進めた後に失敗すると、時刻を進めず、`ClearFault` を呼ぶまで次のStepを拒否する。途中まで変わった状態は戻さない。そのStepの交換の記録は未完了のまま残り、台帳へは移せない。例外で抜けた場合も同じ。
- **失敗の検出:** 流体の非有限値は、連成設定を返す参加者だけを調べる。1つでも異常があれば、どの流体の交換も始めない。
- **熱の対応付け:** 両方の剛体に熱の物体を対応付けた組だけが熱をやり取りする。利用側が同じ組の熱接触を登録していれば、そちらを使う。剛体の破棄か熱の登録の解除で、次のStepに対応が外れる。
- **所有:** 流体の参加者、粒子、熱の物体、交換の記録は利用側が所有する。剛体のWorldと熱のWorldは `SimulationWorld` が所有する。
- **保存量:** 運動量と角運動量は、流体と剛体の状態の変化から別々に求め、台帳で相殺を確認する。数値解の収束は別に判定する。
- **保存と復元:** 対応しない。

## 3. 公開の型の変更

Scene経路の計算、順序、設定、統計は変えていない。次の型を使う外部のコードは書き換えが必要になる。

| 変更前 | 変更後 |
| --- | --- |
| `RigidBodyImpulseSample::m_Entity`、`RigidBodyExchangeOwner::m_Entity`（`EntityHandle`） | `m_Body`（`ExchangeBodyId`）。Entityは `ToExchangeBodyId(EntityHandle)` で変換する |
| `FluidRigidBodyExchange.h` の `BeginRigidBodyImpulse` / `EndRigidBodyImpulse`（Sceneを渡す形） | `SceneRigidBodyImpulse.h` へ移動 |

`RigidBodyWorld` に、形状と材質の取得、剛体の一覧、重力の取得を加えた。`ThermalWorld` に、末尾の熱接触を外す `TruncateContacts` を加えた。

## 4. ライブラリの範囲

`Raven::PhysicsCPU` へ7 cppを追加した。

| Jobs | Heap | PHS06 | PHS07 |
| --- | --- | ---: | ---: |
| ON | ON | 124 | 131 |
| ON | OFF | 123 | 130 |
| OFF | ON | 117 | 124 |
| OFF | OFF | 116 | 123 |

## 5. 検証

Ubuntu 24.04 x86-64 / GCC 13.3.0 / CMake 3.28.3。変更前後の比較と既存自己テストはClangでビルドした。

| 構成 | Root CTest | 別Consumer | 実依存数 | Scene / Renderer / RHI |
| --- | ---: | ---: | ---: | ---: |
| Jobs/Heap Debug・Release | 各20/20 | 各1/1 | 375 | 0 |
| Serial/標準 Release | 20/20 | 1/1 | 347 | 0 |
| Jobs/標準 Release | 20/20 | 1/1 | 373 | 0 |
| Serial/Heap Release | 20/20 | 1/1 | 349 | 0 |

追加したテスト `PhysicsStandalonePHS07`:
- 1組の応答: 正面衝突の解析解、固定の壁の反発、離れた粒子、連成の無効化、対象外の剛体、非有限の粒子。
- 保存量: 法線、圧力、浮力、抵抗、位置補正を含む1 Stepで、台帳の相殺と、観測した運動量・角運動量の変化との一致（許容差 2e-5）。前のStepの記録と別の世代の剛体の拒否。
- 非連成の基準: 触れない剛体と流体を30 Step進め、単独で進めた結果とビット単位で一致。
- 順序と登録: 剛体、流体、交換の順。Step中の呼び出しと重複登録の拒否。
- 失敗: 無効なdt、非有限の流体、受け取れない力積、剛体の二重の更新、例外、非有限の温度。
- 時間: 端数の持ち越し、上限、破棄した時間。
- 熱: 手で登録した熱接触との一致、熱量の保存、離れたときの停止、登録済みの熱接触の優先、対応の解除。
- SPHの水槽に箱を落とす例: 2つのWorldのビット一致と、浮力の向き。

外部Consumerには、利用側の流体を `SimulationWorld` へ登録して進める例を加えた。

追加の確認:
- **変更前後の一致:** Static 3個とDynamic 12個の剛体、最大1,300粒子のSPH、接触と明示の熱接触を含むSceneを240ステップ進めた。位置、回転、速度、角速度、温度、粒子、連成の統計のハッシュが4場面とも一致。1場面あたり約14万〜21万回の接触を含む。
- **SceneとSimulationWorldの一致:** 1,000粒子の流体に球または箱を1個落とし、120ステップ進めた。位置と速度の最大差は0。剛体同士の接触を含む場面は比較していない。
- **既存自己テスト:** AstroWorld、AstroOrbitScene、Electromagnetism、ChargedParticleScene、ThermalWorld、ThermalContactScene、ThermalExchange、TemperatureField、PhysicsConservationMonitor、FluidWorld、FluidRigidBodyExchange、FluidCouplingMeasurement、ContinuumRuntime、SoftRigidBodyExchange、FluidSPH、RigidBodyConservationの16件が変更前後とも成功。
- **Scene Rewind:** `scripts/test-linux-scene-rewind.sh Release` の751項目が成功。
- **ASan/UBSan:** PHS05B、PHS06B、PHS07の独立テストで指摘なし。
- **既存の利用側:** 変更したファイルの影響を受け、比較用のビルドに含まれない80 cppを、ClangとGLFW・OpenGLのヘッダーの代用品で構文検査した。74件は成功。残る6件（`DestructionWallScene`、`SoftBodyClothDemoLayer`、`FluidSPHDemoLayer`、`RunGPUGridFluidDemo`、`VulkanSceneRuntime`、`RHISceneRuntimeFactory`）は、変更前と同じエラーで止まる。

### 性能（Linux、Clang -O1）

上の4場面の1ステップの時間の平均。変更前後を交互に6回ずつ計測した。

| | 最小 | 平均 | 最大 |
| --- | ---: | ---: | ---: |
| 変更前 | 2.848 ms | 2.894 ms | 2.924 ms |
| 変更後 | 2.867 ms | 2.928 ms | 2.974 ms |

変更後の平均は1.2%長い。原因は調べていない。

## 6. 未検証・残課題

- **Windows:** 独立テスト、全体のビルド、既存自己テストはいずれもPRの作成前には実行していない。CIは独立テストとビルドだけを行う。
- **GPU:** GPUの流体との連成は変更していない。実機での確認はしていない。
- **実行できない自己テスト:** SoftBodySqueezeは、Linuxでは変更前後とも異常終了する。原因は調べていない。
- **見送った連成:** §1の表のとおり。追加するには別途承認を得る。
- **保存診断の自動化:** Scene側の `PhysicsConservationMonitor` に当たる、定期的な観測の仕組みは独立した入口に用意していない。利用側が観測と台帳を呼ぶ。
