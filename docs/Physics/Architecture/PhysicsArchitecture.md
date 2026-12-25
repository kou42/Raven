# Physics Architecture

状態: 6層の設計契約を維持。現行実装との照合基準: ec386e3a517dd654d96cd22752b647521c0839a2（2026-12-25 JST）。未実装の接続は [横断設計](PhysicsSubsystemIntegration.md) で区別する。

## 階層と依存方向

```mermaid
flowchart TD
 W[PhysicsSimulationWorld] --> D[Physics Domain]
 D --> S[Solver Interface]
 S --> N[Numerical Algorithm]
 N --> G[Grid / Storage]
 N --> E[Execution Backend]
```

| Layer | 責務 |
|---|---|
| 0 World | lifecycle、fixed step、multi-rate、連成順序 |
| 1 Domain | Fluid、Thermal、Electromagnetism、RigidBody、SoftBody、Astro、Continuum の物理モデル、材料、単位 |
| 2 Solver | 実行時選択、粗粒度 Step/Solve、具体型への委譲 |
| 3 Numerical | 微分、補間、輸送、線形求解 |
| 4 Grid | 幾何、配置、所有権、アクセス、halo |
| 5 Execution | Serial、SIMD、Jobs、GPU/RHI |

4と5は直列階層ではなく独立軸。NumericalからSceneや個別Domainへの逆依存を禁止する。Worldに万能仮想基底を強制せず、既存のCompositionとParticipantを維持する。必要なSolver境界だけvirtualまたはenum dispatchを用いる。

## 現状と移行
PhysicsSimulationWorld.h は複数Domainと連成を統合し、SoftBodyWorld は非所有Registryを保持する。所有権を移さず、登録解除・出力同期・固定ステップの既存契約を守る。連成では物理単位、座標、時刻、世代、保存量を明示し、二重適用を防ぐ。剛体Contact、XPBD、SPHを無理に格子Poissonへ統合しない。

設計修正時の方針: 初期PhaseではWorldを変更せず、数値基盤確立後にDomainごとにアダプターで移行する。既存公開APIと回帰テストを維持する。Phase 0〜10 の採用範囲の完了記録は [実装進捗](../Roadmap/ImplementationProgress.md) を参照。

## Phase 8 の Domain 統合

| Domain | 数値層へ渡すデータと Domain 側に残る責務 |
| --- | --- |
| Thermal | `GridTemperatureField` は格子幾何の逆変換とセル配置の線形化を温度評価と粒子熱源で共用する。セル所属は従来の半開区間と切り捨てに従う。端のセル中心が丸めで区別できない既存格子には従来の検索を使う。拡散係数への変換、熱容量、熱源の単位と温度の公開は Thermal が管理し、保存型面輸送は `ComputeClosedGridTransport` が行う。 |
| Fluid | MAC の面配置と境界を Domain が組み立て、圧力射影は `PoissonOperator` と静的 PCG を使う。格子サンプリングと出発点の計算には既存の補間・輸送契約を使う。 |
| Electromagnetism | 静電・定常電流は電極、境界と材料から自由セルの線形系を組み立て、静的 PCG に渡す。診断は元の物理単位で評価する。Yee は辺・面の curl を数値層に委譲し、材料、時間積分、吸収境界は Domain 側で保持する。 |

`PhysicsSimulationWorld` と熱連成が時刻、完了済みの速度・熱源の世代、同じ tick の二重適用防止を担当する。数値層は組み立て済みの入力と候補結果を扱い、連成の発行順や結果の公開を扱う責務は Domain と World にある。

## 2026-12-25 の責務境界の補足

- Math は物理ドメイン非依存の代数、テンソル、自動微分、汎用求解・最適化・確率計算を提供する。Math → Physics の逆依存は禁止する。
- Continuum はドメイン層の連続体モデルと FEM 離散化・求解入口を持つ。材料・ひずみ・応力・要素・境界拘束を管理し、汎用求解は Math に委譲する。既存の XPBD SoftBody を置き換えたものではない。すべての Continuum 処理が Physics/Numerical を経由する必要はない。
- Physics/Numerical は格子や配置、境界、輸送、AMR、Poisson、実行計画などの物理数値計算に固有の契約を持つ。汎用 Math の演算子・アルゴリズムを利用できるが、Scene / 個別 Domain の所有権や更新順序を扱わない。
- Conservation は独立した横断基盤である。Core / Diagnostics は物理量の範囲・単位・時刻・有効性と収支残差、MassProperties は物理質量・重心・慣性を提供する。状態の正本は Domain / Solver に残す。保存診断のためだけに汎用 Solver や格子演算を Conservation へ移さない。
- PhysicsSimulationWorld の現行 Step では Astro / EM 外力、Rigid、Fluid、SoftBody と反作用、Thermal を順に処理する。Continuum の汎用 Participant、共通保存量 Collector / Exchange Ledger / Budget の自動実行は確認できていない。将来の接続は別途設計・承認する。
- Ragdoll の関節 motor と接触の連立速度解決は既存制御・剛体経路の発展であり、6層構造を変更しない。[RC18 の採用条件と未検証範囲](../../../roadmap/new/computational_science/Raven_Ragdoll_Contact_Roadmap.md) を参照。

詳細の依存図、現行API、将来の観測点と制約は [PhysicsSubsystemIntegration](PhysicsSubsystemIntegration.md) を参照。これは既存契約の整理であり、ファイル移動、API統合、新しい World 更新順序の採用を決定するものではない。
