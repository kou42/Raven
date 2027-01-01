---
schema_version: 1
id: raven-physics-standalone-phs06-implementation
title: "Raven Physics Standalone — PHS06A / PHS06B 各DomainのCPU入口"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-01"
scope: "熱・電磁気・天体・流体・柔体・連続体の計算を、SceneとRHIなしで使えるようにCPUライブラリへ加える。"
status_evidence: "Linux GCC 13.3でJobs/HeapのDebug・Release、Serial/標準、Jobs/標準、Serial/HeapのRelease各19 CTest＋外部Consumer、依存監査、ASan/UBSan、変更前後のScene経路600ステップ×4場面のビット一致、既存自己テスト14件、Scene Rewind 751項目。Windowsは未実行。"
tags: [physics, standalone, cpu, thermal, electromagnetism, astro, fluid, soft-body, continuum]
---

# PHS06A / PHS06B — 各DomainのCPU入口

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [#687](https://github.com/kou42/Raven/pull/687) の `2e5b211c`（反発係数とSleepの修正）。
- 承認: 2027-01-01 21:51 JST、ユーザーから「修正後にPHS06A、PHS06Bの対応」の依頼を受領。1つのPRにまとめ、commitをIDごとに分けた。
- 対象外: Domain間の連成と固定Stepの統合（PHS07）、GPU（PHS08）、計算式と既定値の変更。

## 1. PHS06A — 熱・電磁気・天体

| Sceneを使わない入口 | Scene側 | 内容 |
| --- | --- | --- |
| `Thermal/ThermalWorld` | `ThermalSystem`（変更なし） | 伝導、対流、放射、相変化。温度場の登録 |
| `Electromagnetism/ElectromagneticWorld`（新規） | `ElectromagneticSystem` | 電場・磁場の登録、qE、q(v×B)、Boris法、Coulomb相互作用 |
| `Astro/AstroGravityWorld`（新規） | `AstroWorld` | Solverの選択、更新の間引きとCache、診断、重力 |
| `Electromagnetism/YeeFDTD` ほか既存の計算 | なし | 変更なしでライブラリへ追加 |

- **Scene側の入口:** `ElectromagneticSystem` と `AstroWorld` は新しいWorldを継承し、剛体からの収集と力の加算だけを行う。既存の関数名、設定、統計、巻き戻しは変えていない。
- **天体の番号:** `AstroBodyState::Entity`（`EntityHandle`）を `Id`（`AstroBodyId`、番号と世代）へ変えた。Scene側はEntityの番号と世代をそのまま写す。番号を再利用した天体や並び順の変更では、従来どおりCacheを使わない。`AstroBodySet::m_CountedEntities` は `m_CountedBodies` になった。
- **交換の記録:** `FluidRigidBodyExchange.h` のうちSceneに依存しない型を `Coupling/ExchangeStepLog.h` へ移した。これで `ThermalWorld` がSceneを読み込まなくなった。

### 契約

| 項目 | 熱 | 電磁気 | 天体 |
| --- | --- | --- | --- |
| 単位 | K、J、W/K、s | m、C、T、N、s | kg、m、N、s（重力定数を変えれば別の尺度も可） |
| 精度 | float | 位置と力はfloat、Coulombの距離とBorisの途中はdouble。Yeeはすべてdouble | double |
| 所有 | 物体と温度場は利用側 | 場は利用側。荷電物体は呼び出しごとに渡す | 天体は呼び出しごとに渡す |
| 時間 | `Step` が内部で細分する（既定の上限64回） | 力だけを返す。積分は利用側 | 力だけを返す。積分は利用側 |
| 不正な入力 | dtが0以下か非有限なら何も変えない | Coulombは非有限の位置・電荷、Borisは0以下か非有限のdtと逆質量で `false` | 無効・重複した番号、負の質量、非有限値で `false`。Cacheは残る |
| 特異点 | なし | 同じ位置の電荷は力0。最小距離より近い組は、その距離での大きさに抑える | 左に同じ |

- **登録の寿命:** 場と熱の物体は非所有で参照する。利用側は、破棄する前に登録を外す。
- **Yeeの境界:** 周期、完全導体、吸収の3種類。上限を超える刻みは `Step` が拒否する。

## 2. PHS06B — 流体・柔体・連続体

既存の `SPHSolver`、`SoftBodySolver`、`ContinuumWorld` をそのまま入口にした。新しいWorldは作っていない。

- **流体の参加口:** `FluidSimulationParticipant.h` は連成設定を前方宣言だけにした。SceneとRHIを読み込まず、利用側で実装できる。連成設定を使う側は `FluidCouplingBinding.h` も読み込む。
- **GPU:** `SPHExecution`、`GPUSPH`、`GPUGridFluid`、`SceneFluidSimulation` はRHIかSceneに依存するため、ライブラリに入れていない。CPU・GPU・Autoの選択、確定状態、失敗時の戻り方は変更していない。
- **不正な時間刻み:** `SPHSolver::Step` と柔体の4つのStepは、非有限のdtでも何も変えずに戻る。`ThermalWorld::Step` も同じ。有限のdtの計算は変えていない。

| 項目 | 流体（SPH） | 流体（MAC格子） | 柔体 | 連続体 |
| --- | --- | --- | --- | --- |
| 精度 | float | double | float | double |
| 時間 | CFLで細分（既定の上限16回）。無効にすると1回 | 刻みは利用側が指定 | 細分しない | 準備時の刻みに固定。違う刻みは拒否 |
| 境界 | 軸に平行な箱 | 壁、周期、自由表面 | 球、Capsule、平面 | 節点の変位の固定 |
| 所有 | 粒子の配列は利用側。並び順を保つ | 速度の配列は利用側 | 粒子と拘束はSolver | 参加者は利用側。Worldは参照だけ |

- **柔体の作業領域:** 既定では `SoftBodySolver` ごとに256 KiBの `FrameAllocator` を持つ。中身は1 Stepの間だけ有効で、不足してもHeapへは切り替えない。大きな布では `TemporaryAllocatorMode::Heap` を選ぶ。両方の結果は一致する。

## 3. ライブラリの範囲

`Raven::PhysicsCPU` へ63 cpp（PHS06A 28件、PHS06B 35件）を追加した。

| Jobs | Heap | PHS05（Sleepの修正後） | PHS06 |
| --- | --- | ---: | ---: |
| ON | ON | 61 | 124 |
| ON | OFF | 60 | 123 |
| OFF | ON | 54 | 117 |
| OFF | OFF | 53 | 116 |

`PhysicsStandalonePHS02` は流体と柔体のcppを個別に加えていたが、製品archiveだけをリンクする形に変えた。依存監査のJobsの確認は、関数の引数に現れる型名ではなく、`JobSystem` の実体を調べるようにした。`SPHSolver::Step` の引数が `JobSystem*` の前方宣言を含むためである。

## 4. 検証

Ubuntu 24.04 x86-64 / GCC 13.3.0 / CMake 3.28.3。変更前後の比較と既存自己テストはClangでビルドした。

| 構成 | Root CTest | 別Consumer | 実依存数 | Scene / Renderer / RHI |
| --- | ---: | ---: | ---: | ---: |
| Jobs/Heap Debug・Release | 各19/19 | 各1/1 | 357 | 0 |
| Serial/標準 Release | 19/19 | 1/1 | 329 | 0 |
| Jobs/標準 Release | 19/19 | 1/1 | 355 | 0 |
| Serial/Heap Release | 19/19 | 1/1 | 331 | 0 |

追加したテスト:
- `PhysicsStandalonePHS06A`: 伝導と冷却の解析解、放射、相変化、温度場、電場と磁場、Borisの10周と速さ、Coulombの引力と斥力、Barnes-HutとDirectの比較、切替の閾値、Yeeの安定限界、2体の軌道とエネルギー、最小距離、Cacheと世代、保存と復元、不正な入力。
- `PhysicsStandalonePHS06B`: SPHの密度・境界・CFL、MACの投影、布（自己衝突、Heapと内蔵領域の一致）、ゼリーの体積、四面体の静的な変位と反力、動的な連続体、独立した2つのインスタンスの一致、不正な時間刻み。
- `PhysicsStandalonePHS06SelfTests`: Sceneを使わない既存の自己テスト13件。Releaseでも `assert` を有効にする。
- 既存の連続体テスト4件（Assembly、Conservation、Dynamics、Hyperelastic）。
- 外部Consumer: 重力と電場の力を `RigidBodyWorld` へ渡す例と、熱・流体・柔体・連続体の計算。

追加の確認:
- **変更前後の一致:** 60個の剛体に重力と電磁気を働かせ、600ステップ進めた。位置、速度、角速度、Sleep、統計、エネルギーのハッシュが4場面とも一致。場面はDirect、Near / Farの分割とBarnes-Hut、および各々のBoris法。
- **既存自己テスト:** AstroWorld、AstroOrbitScene、Electromagnetism、ChargedParticleScene、ThermalWorld、ThermalContactScene、ThermalExchange、TemperatureField、PhysicsConservationMonitor、FluidWorld、FluidRigidBodyExchange、FluidCouplingMeasurement、ContinuumRuntime、SoftRigidBodyExchangeの14件が変更前後とも成功。
- **Scene Rewind:** `scripts/test-linux-scene-rewind.sh Release` の751項目が成功。
- **ASan/UBSan:** 新規テスト2件と、Sceneを使わない自己テスト13件で指摘なし。
- **既存の利用側:** 変更したヘッダーへ到達し、比較用のビルドに含まれない101 cppを、ClangとGLFW・OpenGLのヘッダーの代用品で構文検査した。95件は成功。4件は変更前からのエラーか、代用品に定義がないOpenGLの名前だけで止まる（`DestructionWallScene`、`SoftBodyClothDemoLayer`、`RunGPUGridFluidDemo`、`FluidSPHDemoLayer`）。2件（`RHISceneRuntimeFactory`、`VulkanSceneRuntime`）はSDKがなく確認できない。

### 性能（Linux、Clang -O2）

重力と電磁気を含むSceneの1ステップの時間。60個の剛体を600ステップ進めた平均で、1回の計測。

| 場面 | 変更前 | 変更後 |
| --- | ---: | ---: |
| Direct | 0.0467 ms | 0.0466 ms |
| Near / FarとBarnes-Hut | 0.1073 ms | 0.1068 ms |
| Direct、Boris法 | 0.0464 ms | 0.0470 ms |
| Near / FarとBarnes-Hut、Boris法 | 0.1105 ms | 0.1092 ms |

## 5. 未検証・残課題

- **Windows:** 独立テスト、全体のビルド、既存自己テストはいずれもPRの作成前には実行していない。CIは独立テストとビルドだけを行う。
- **GPU:** CPU・GPUの選択に関わるコードは変更していない。実機での確認はしていない。
- **実行できない自己テスト:** SoftBodySqueezeは、Linuxでは変更前後とも異常終了する。原因は調べていない。
- **公開の型の変更:** `AstroBodyState::Entity` と `AstroBodySet::m_CountedEntities` を使う外部のコードは、書き換えが必要になる。
- **連成:** Fluid↔Rigid、格子と熱、保存量の統合は、従来どおりScene側の `PhysicsSimulationWorld` が行う。独立した入口はPHS07で扱い、開始には別途承認を得る。
