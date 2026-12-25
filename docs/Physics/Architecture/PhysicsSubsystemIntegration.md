# Physics Subsystem Integration — Conservation / Continuum / Numerical

照合日: 2026-12-25 JST。基準 master: ec386e3a517dd654d96cd22752b647521c0839a2（PR #590）。

状態: 現行実装と既存設計契約の同期。今後の接続案は候補であり、C++ の新規設計承認・配置変更・Solver の統合を行うものではない。

## 1. 目的と範囲

既存の [6層設計](PhysicsArchitecture.md) を維持し、Math の汎用算法と Physics の物理モデル・離散化・保存診断を混同しない。最新の FEM、陰的輸送、確率過程、質量特性の利用関係を明示し、後続の保存性検証や Runtime 統合の判断基準とする。コード、実装計画、個別テスト結果は既存の正本を参照する。

## 2. 現行の依存・利用と将来の接続

矢印は利用側から提供側への依存・呼び出しを示す概念図であり、全 include / 実行順序を表すものではない。破線は今後の候補（未実装・未認定の共通接続）。

```mermaid
flowchart TD
    W[PhysicsSimulationWorld] --> D[既存 Domain / Coupling]
    D --> N[Physics / Numerical]
    D --> MP["Conservation / MassProperties（剛体の利用経路）"]
    C["Physics / Continuum（独立 FEM の入口）"] --> M[Math]
    N --> M
    N --> G[Grid / AMR]
    N --> E[Execution / RHI]
    MP --> CC[Conservation / Core]
    CD[Conservation / Diagnostics] --> CC
    W -. Participant候補 .-> C
    W -. 観測点候補 .-> O[Domain Collector / Ledger / Budget 候補]
    O -. 読取候補 .-> D
    O -. 読取候補 .-> C
    O -. 測定入力 .-> CD
```

| 領域 | 現在の責務 | 持たせない責務 |
|---|---|---|
| Math | スカラー・ベクトル・行列・テンソル、自動微分、汎用線形求解、最適化、SDE | Scene / 物理単位・格子境界・材料 / World の所有権 |
| Physics/Continuum | 材料構成則、静止形状・要素、応力、内力、全体組立、拘束、FEM の解法入口 | 汎用求解アルゴリズムの重複実装、格子 Poisson への強制統合、World の所有 |
| Physics/Numerical | 物理格子・境界・stencil・補間・輸送・AMR・Poisson、実行方式とリソース、物理向け数値モデル | Scene / Domain の所有権、材料・外力・更新の公開順序、全物理状態の保存診断 |
| Conservation/Core・Diagnostics | 保存量の種類、SI、scope / frame / clock / validity、入力測定値からの残差・許容値判定 | 物理状態の所有、Domain の積分、未計測値の推定、状態補正 |
| Conservation/MassProperties | 質量・体積・中心慣性・平行軸・複合形状の質量特性 | 可動性、逆質量の Solver 方針、Scene 変換・更新 |
| World / Domain / Coupling | 状態・材料の正本、時刻・stage・generation・所有者、実際の力・流束・交換の適用と結果公開 | 共通数学アルゴリズムの再実装、診断のための二重 Step |

Conservation は 6層の直列階層を追加するものではない。既存の MassProperties は剛体から利用される横断ユーティリティであり、Core / Diagnostics は将来、観測用の入力を利用側が供給する。Continuum と Numerical を Conservation のサブモジュールへ移動しない。

### 2.1 固定 SHA での直接 include 確認

| 対象 | C++ファイル数 | 確認結果 |
|---|---:|---|
| Conservation | 18 | Raven 内の直接 include は Conservation 内のみ。Core は標準ライブラリ、Diagnostics / MassProperties は Core の型を参照。 |
| Continuum | 23 | Raven 内の直接 include は Continuum 内と Math。Numerical / Conservation / Scene の直接 include は確認されない。 |
| Numerical | 69 | Raven 内の外部直接 include は Math、Core の JobSystem / FlatHashMap / HeapAllocator、Renderer の Compute / RHI。個別 Domain / Continuum / Conservation / Scene の直接 include は確認されない。 |

取得した .h / .cpp / .inl の include 行を静的抽出した結果（計110件、Numerical の README 2件は除外）。間接依存、条件付きコンパイルの全構成、リンク依存、全 Math ファイルの再監査を意味しない。Math → Physics、Foundation → Runtime 禁止と ProjectReference 循環の既存監査は [Engine Integration Roadmap](../../../roadmap/new/computational_science/Raven_Engine_Integration_Roadmap.md) の固定実装 SHA の記録を参照する。

## 3. 実際の接続経路

### 3.1 Continuum → Math

| 現在の C++ 入口 | 受け渡し | 検証・制約 |
|---|---|---|
| [LinearElasticMaterial](../../../Root/Root/Raven/Physics/Continuum/LinearElasticMaterial.h) / [LinearTetElement](../../../Root/Root/Raven/Physics/Continuum/LinearTetElement.h) | Young 率・Poisson 比・微小ひずみから応力、4階弾性テンソル、要素剛性と内力を計算。Math の Matrix / Tensor / DenseMatrix を利用。 | CM01–02 の材料・剛体モード・要素試験。 |
| [LinearElasticAssembly](../../../Root/Root/Raven/Physics/Continuum/LinearElasticAssembly.h) / [LinearElasticStatic](../../../Root/Root/Raven/Physics/Continuum/LinearElasticStatic.cpp) | 自由度 3i + 軸、CSR 組立と Dirichlet 消去、Math の SolveMatrixFreePCG による静的求解。 | CM03–05。拘束不足、非収束を区別。 |
| [LinearElasticDynamics](../../../Root/Root/Raven/Physics/Continuum/LinearElasticDynamics.cpp) | 集中質量・Newmark 平均加速度法の有効線形系を Math PCG で解く。 | CA02。線形モデルの動的解析。 |
| [NeoHookeanMaterial](../../../Root/Root/Raven/Physics/Continuum/NeoHookeanMaterial.h) / [HyperelasticStatic](../../../Root/Root/Raven/Physics/Continuum/HyperelasticStatic.cpp) | 圧縮性 Neo-Hookean のエネルギー、第1 Piola–Kirchhoff 応力、4階接線を用いた有限変形静的 FEM。Math の MinimizePreconditionedTrustRegionNewtonCG と必要時の Newton 補正を使用。 | CA03–04。解析式の実装を自動微分等の参照検証と区別。動的有限変形・追従荷重・接触は対象外。 |
| [LinearElasticMatrixFree](../../../Root/Root/Raven/Physics/Continuum/LinearElasticMatrixFree.h) / [AveragedNodalPressure](../../../Root/Root/Raven/Physics/Continuum/AveragedNodalPressure.h) | CSR と同じ線形剛性作用 Kx を組立なしで評価、または平均節点圧力による線形体積ロッキング対策。 | CA05–06。matrix-free は CA02 / CA04 の求解に未接続。平均節点圧力は動的・有限変形未接続。粗格子で常に高精度なわけではない。 |

例えば微小ひずみ線形弾性では σ = C : ε（C は4階弾性テンソル）、要素剛性 Ke = ∫ Bᵀ D B dV、全体の自由自由度系を Kff uf = ff − Kfc uc として解く。B は変位・ひずみ行列、D は Voigt 表記の弾性行列、u は変位、f は荷重、添字 f / c は自由 / 拘束自由度。有限変形では F = ∂x/∂X、P = ∂Ψ/∂F、接線 A = ∂P/∂F。F は無次元、Ψ と P の単位は J/m³ と Pa。P と Cauchy 応力 σ は同じ応力尺度ではない（J = det F > 0 なら σ = J⁻¹ P Fᵀ）。Math 側でテンソル演算を提供し、材料のエネルギー、応力尺度、自由度・拘束・単位と公開条件は Continuum 側で管理する。

FEM の採用範囲、試験と未検証条件は [Continuum Roadmap](../../../roadmap/new/computational_science/Raven_Continuum_Roadmap.md) §9〜19、[Engine Integration](../../../roadmap/new/computational_science/Raven_Engine_Integration_Roadmap.md) の EI05 を参照。例として CA05 の MSVC Release n=32 では、matrix-free は CSR より構築が速く保持容量が少ないが、PCG 全体は遅い。CSR の一律置換はしない。

### 3.2 Numerical → Math・Execution

- 既存の Phase 8 の MAC 圧力射影・静電/定常電流の静的 PCG は Physics/Numerical/Linear を利用する。熱・Yee の差分・保存型輸送も既存契約を維持する。[NumericalArchitecture](NumericalArchitecture.md) 参照。
- [ImplicitGridTransportOperator](../../../Root/Root/Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h) は閉領域の上流移流・拡散の増減写像 T から A = I − T を構成し、Math の GMRES 用の MatrixFreeOperator を満たす。移流がある一般の非対称系に SPD 前提の CG を適用しない。列和 1ᵀT = 0 の離散収支と、実際の求解残差・非負性・精度は別々に検証する。AN02 の検証入口であり、既存 Runtime の全輸送を陰的に切り替えたわけではない。
- [LangevinParticle](../../../Root/Root/Raven/Physics/Numerical/Stochastic/LangevinParticle.h) は SI の自由粒子モデルを Math の Wiener 増分・Euler–Maruyama・OU 遷移に接続する。熱浴・摩擦のある確率系を孤立した力学系と同じ軌道ごとのエネルギー保存で判定しない。一般 GPU SDE と PhysicsWorld 統合は未確認・後続候補。
- AMR / Sparse の格子実装では共有面流束、粗細流束補正、被覆セルの同期を Numerical / Coupling に残す。固定 2D / 3D AMR は動的 2D / 3D AMR の完成を意味しない。GPU AMR は現行の固定1D・2階層に限定する。

### 3.3 RigidBody → Conservation/MassProperties

[ComputeRigidBodyMassProperties](../../../Root/Root/Raven/Physics/RigidBodyMassProperties.cpp) は形状中心を基準とした質量特性のアダプターであり、Capsule は LegacyCylinder が既定で Exact は明示選択。それ自体は Solver の厳密 Capsule 慣性への自動切替ではない。[CenterOfMassIntegration](../../../Root/Root/Raven/Physics/CenterOfMassIntegration.cpp) は管理側が生成した対応 Dynamic プリミティブについて ShapeCenter を opt-in で有効化する。既存 Scene は LegacyOrigin を維持。Sphere の Offset は既存互換の world 固定、他の形状は回転した local offset。

剛体の運動状態は Solver / Component が所有し、質量特性はその物理的入力として利用する。剛体の P = mv、固定慣性原点 O に関する L = (c − O) × mv + I_world ω、K = ½m|v|² + ½ω·I_worldω は将来 Collector で独立に測定する候補。形状中心、速度が定義された点、単位と原点を一致させる。重心モード切替や質量変更を孤立系の保存更新と同一視しない。

## 4. 保存診断と状態の観測（接続候補・未実装）

現在の [PhysicsSimulationWorld::StepSimulation](../../../Root/Root/Raven/Physics/PhysicsSimulationWorld.cpp) は入力 Transform の有効性を確認し、World の tick / 時刻を更新した後、Astro / EM 外力を蓄積、Rigid、Fluid と反作用、SoftBody と反作用、Thermal の順に進める。同期・世代の既存契約を維持し、ここへ汎用 FEM の Step や共通診断の実行を追加済みとは扱わない。

```mermaid
flowchart LR
    A[前状態の独立測定] --> B[既存 Domain / Solver 更新]
    B --> C[完了後状態の独立測定]
    B -. 実適用交換 .-> E[Ledger 候補]
    A --> R[収支残差判定]
    C --> R
    E -. 正味交換 .-> R
    R --> D[診断・表示 候補]
```

将来の Collector / Ledger / Budget の責務を以下のように限定する。図は候補のデータフローであって現在の呼び出し関係ではない。

1. Domain / Solver を状態の正本とする。観測点は Step 前、成功した更新や連成の適用後、完全に同期した状態などを対象に設計する。異なる stage の状態を混在させない。
2. Collector は測定対象の物理自由度と所有者を定義し、状態と同じ SI・慣性座標系・固定原点・時刻で独立に集計する。AMR の被覆粗セル、Astro と対応 Rigid、場と粒子の相互作用等を二重計上しない。
3. Ledger は計算上の候補ではなく、実際に適用した交換を記録する。外部仕事、熱、力積、角力積、境界流束、未モデル化の散逸の所属と符号を区別し、内部交換を系全体に再加算しない。接触・拘束・固定点の反力も系の境界に応じて分類する。
4. Budget は同じ観測区間の before / after / netExchange を組み立てる。部分失敗・時刻の不一致・未計測は Missing / Invalid として扱い、ゼロを推定しない。
5. 既存の EvaluateResidual で R = Q_after − Q_before − Q_netExchange を評価する。許容値は absTol + relTol × scale、ベクトルはノルムで判定。量の単位・スケールを明示し、Pass / Fail / NotEvaluated を区別する。

線形求解の r = b − Ax の収束、保存型離散化の共有面相殺、物理保存量の収支、非負性・安定性、解析解との誤差をそれぞれ独立に検証する。FEM のエネルギー残差には外力仕事・拘束反力の仕事と必要な散逸を含める。静的平衡の内外力残差は時間発展中の運動量保存とは別の診断である。

## 5. 将来の設計判断と検証順序（提案）

| 順序 | 候補 | 完了条件・制約 |
|---|---|---|
| 1 | CC01 の上に独立 Snapshot / Collector と単一 Domain の収支を設計 | 範囲・単位・原点・時刻・有効性、解析解、既知ゼロ / 未計測、開放系 / 孤立系、失敗時の判定を分離。まず既存テスト再実行。 |
| 2 | Domain adapters と連成 Ledger / Budget | Rigid / Soft / Fluid / Thermal / EM / Astro / Continuum の必要な量、所有者、実適用と境界交換を明示。内部相殺、重複、generation 不一致の回帰。 |
| 3 | Continuum の Runtime 接続と連続体の収支 | 静的参照と状態を持つ動的入口を区別。FEM の Scene / Participant / 寿命、拘束・接触、固定 dt、力と反力、更新失敗と公開を設計。非線形動的 FEM は別マイルストーン。 |
| 4 | 数値解法・実行方式の横断比較 | Math / Physics の共通契約が成立する問題だけ同等誤差で比較、失敗時出力・停止条件・前処理・Workspace・CPU/GPUの計測を揃える。共通化の採否は結果に基づく。 |

詳細なマイルストーン・実装対象・試験条件は [PSI 統合ロードマップ](../Roadmap/PhysicsSubsystemIntegrationRoadmap.md)、[Codex 実装指示書](../Roadmap/PhysicsSubsystemIntegrationImplementationGuide.md)、[検証計画](../Roadmap/PhysicsSubsystemIntegrationValidationPlan.md) を参照（未承認案）。

各候補の順序は既存契約の整理から導く提案であり、採用・工数・API の決定ではない。設計変更時は ADR、実装時は AGENTS.md のマイルストーン承認、実行検証の記録を必要とする。

## 6. 根拠と未検証範囲

- [保存則の現行実装状況とギャップ](../Conservation/Audit/ConservationImplementationStatus.md)、[数値物理設計修正の進捗](../Roadmap/ImplementationProgress.md) を併読する。
- 各計算科学分野の採用範囲・テスト・性能表は [Master Roadmap](../../../roadmap/new/computational_science/Raven_Computational_Science_Roadmap.md)、[Advanced Numerical](../../../roadmap/new/computational_science/Raven_Advanced_Numerical_Roadmap.md)、[Continuum](../../../roadmap/new/computational_science/Raven_Continuum_Roadmap.md)、[Stochastic](../../../roadmap/new/computational_science/Raven_Stochastic_Roadmap.md) を正本とする。
- 基準 SHA の GitHub Debug x64 / Release x64 チェックは success。今回の文書更新は110 C++ ファイルの直接 include 抽出と代表的な公開 API / 呼び出し・過去の検証記録の照合であり、新規ビルド、専用テストの実行、全シミュレーションの保存性認定・性能保証は行っていない。
