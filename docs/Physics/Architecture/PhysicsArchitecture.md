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
