# Physics Architecture

状態: 目標設計（未実装項目を含む）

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
| 1 Domain | Fluid、Thermal、Electromagnetism、RigidBody、SoftBody、Astro の物理モデル、材料、単位 |
| 2 Solver | 実行時選択、粗粒度 Step/Solve、具体型への委譲 |
| 3 Numerical | 微分、補間、輸送、線形求解 |
| 4 Grid | 幾何、配置、所有権、アクセス、halo |
| 5 Execution | Serial、SIMD、Jobs、GPU/RHI |

4と5は直列階層ではなく独立軸。NumericalからSceneや個別Domainへの逆依存を禁止する。Worldに万能仮想基底を強制せず、既存のCompositionとParticipantを維持する。必要なSolver境界だけvirtualまたはenum dispatchを用いる。

## 現状と移行
PhysicsSimulationWorld.h は複数Domainと連成を統合し、SoftBodyWorld は非所有Registryを保持する。所有権を移さず、登録解除・出力同期・固定ステップの既存契約を守る。連成では物理単位、座標、時刻、世代、保存量を明示し、二重適用を防ぐ。剛体Contact、XPBD、SPHを無理に格子Poissonへ統合しない。

初期PhaseではWorldを変更しない。数値基盤確立後にDomainごとにアダプターで移行し、既存公開APIと回帰テストを維持する。

## Phase 8 の Domain 統合

| Domain | 数値層へ渡すデータと Domain 側に残る責務 |
| --- | --- |
| Thermal | `GridTemperatureField` は格子幾何の逆変換とセル配置の線形化を温度評価と粒子熱源で共用する。セル所属は従来の半開区間と切り捨てに従う。端のセル中心が丸めで区別できない既存格子には従来の検索を使う。拡散係数への変換、熱容量、熱源の単位と温度の公開は Thermal が管理し、保存型面輸送は `ComputeClosedGridTransport` が行う。 |
| Fluid | MAC の面配置と境界を Domain が組み立て、圧力射影は `PoissonOperator` と静的 PCG を使う。格子サンプリングと出発点の計算には既存の補間・輸送契約を使う。 |
| Electromagnetism | 静電・定常電流は電極、境界と材料から自由セルの線形系を組み立て、静的 PCG に渡す。診断は元の物理単位で評価する。Yee は辺・面の curl を数値層に委譲し、材料、時間積分、吸収境界は Domain 側で保持する。 |

`PhysicsSimulationWorld` と熱連成が時刻、完了済みの速度・熱源の世代、同じ tick の二重適用防止を担当する。数値層は組み立て済みの入力と候補結果を扱い、連成の発行順や結果の公開を扱う責務は Domain と World にある。
