# Raven Physics Subsystem Integration Roadmap — PSI00〜PSI12

作成日: 2026-12-25 JST  
調査基準: master b840cce8044ab6296eb9d417b1c5ec926ec8468d（PR #591 マージ済み）。  
状態: **PSI00〜PSI12の採用範囲を実施（2026-12-26）**。結果は[PSI11の結果](PhysicsSubsystemIntegrationResults.md)と[終了監査](../Conservation/Audit/ConservationImplementationStatus.md#7-psi00psi12-終了監査2026-12-26)にある。以下は開始前の計画で、各IDは個別に承認を得て進めた。既存の Phase / CC / MP / CM / CA / AN / EI 等の番号とは独立する。PSI は Physics Subsystem Integration を表す。

## 1. 目標と終了時の姿

Math、Physics/Continuum、Physics/Numerical、Physics/Conservation の既存の分離を維持しながら、物理量を独立して採取し、実際に適用された境界交換を観測し、異なる物理システムの収支を同じ意味契約で検証できるようにする。最初は CPU・単一 Domain・固定区間・限定された量で合格根拠を作り、後に連成・FEM・GPU へ拡張する。

| 現行の基盤（実装あり） | 採用範囲・制約 | この計画で追加するもの |
|---|---|---|
| CC01 | ConservationContext、Measurement、Residual、Tolerance。5量、SI、scope、frame、時刻、原点。 | Snapshot、選択・所有者・世代検証、独立 Collector、区間 Budget。 |
| MP01〜03 | 質量特性、対応プリミティブ、形状中心の慣性、限定 opt-in COM。LegacyOrigin 既定、Capsule legacy 慣性既定。 | 限定 RigidBody の読み取り専用診断。既存 Solver の運動を変えない。 |
| Continuum CM/CA | 線形静的、Newmark 動的、Neo-Hookean 静的、matrix-free、locking 対策。独立入口。 | 独立した計測、線形動的 FEM の opt-in Runtime 接続。 |
| Numerical AN/既存 Phase | 格子、流束、AMR、Poisson、PCG、陰的輸送 GMRES、実行 backend。 | 独立収支検証と同等条件比較。 |
| World / Coupling | StepSimulation と SynchronizeOutputs の分離、既存 Rigid/Fluid/Soft/Thermal 順序、Astro/EM 外力、熱 generation。 | 完了状態の観測、実適用 Ledger、診断公開。 |

根拠: [横断設計](../Architecture/PhysicsSubsystemIntegration.md)、[保存則の現状](../Conservation/Audit/ConservationImplementationStatus.md)、[旧監査](../Conservation/Audit/ConservationGapAnalysis.md)、[CC01](../Conservation/Design/ConservationCore.md)、[MP03](../Conservation/Design/CenterOfMassIntegration.md)。旧監査の G01〜G13 と既存テストIDは変更しない。

## 2. 原則・非対象

- 物理状態の正本は Domain / Solver。Collector は状態を変更せず、Ledger は実適用交換を観察し、Budget は区間収支を組み立て、既存 EvaluateResidual が診断する。診断は制御・補正へ自動接続しない。
- Math は Physics や Scene を include しない。Continuum は Math と材料・離散モデル、Numerical は格子・境界・解法・backend を担当する。Conservation/Core と Diagnostics は Domain / Scene / Renderer に依存しない。Domain 依存の adapter は Domain 側（または Runtime 境界）に置く。
- 新規の汎用 ConservationSolver、全 Solver の共通基底クラス、Physics/Math の強制的な Linear Solver 統合は作らない。既存静的ポリモーフィズムと Execution 分離を維持。
- 物理的な保存量、モデル内部分量（例: 運動エネルギー）、数値方程式残差、局所保存性、精度、安定性、非負性、確率統計を区別する。閉鎖系であっても外部仕事・熱はあり得る。
- 診断は opt-in・読み取り専用。通常経路の演算順、Scene 保存形式、既存 COM、Capsule 慣性の既定値、GPU 同期方式を暗黙に変えない。
- 新規の非線形動的 FEM、接触・破壊の FEM、汎用動的多次元 GPU AMR、現代物理はこの計画の非対象。G04〜G09 の仮説を欠陥として決めつけず、再現後の修正は別承認とする。

## 3. 作業分解と依存関係

各サブIDも独立した承認・PR単位。表のファイルは予定、実装開始前に最新版で確定する。詳細契約・変更範囲は [Codex 実装指示書](PhysicsSubsystemIntegrationImplementationGuide.md)、具体的試験は [検証計画](PhysicsSubsystemIntegrationValidationPlan.md) を必ず併読する。

| ID | 優先 | 目的・成果物 | 前提 | 完了の最低条件 |
|---|---|---|---|---|
| PSI00 | P0 | 基準固定、既存試験再実行、API/所有者/失敗経路監査、ADR案・対象/試験/閾値確定 | PR #591 | 実行証拠と未確認一覧。PSI01 の開始票を提示。 |
| PSI01 | P0 | 共通 Snapshot、読み取り専用 Collector 用入力、量別 coverage・選択・世代、決定的集計 | PSI00 | 合成データで5量、重複・未計測・不正・overflow・空集合試験。Domain変更なし。 |
| PSI02 | P0 | Budget の区間・符号・交換完全性、Tolerance/Residual の再利用 | PSI01 | 解析収支、既知ゼロと欠落、外部流入出、異区間・異モデル拒否。World変更なし。 |
| PSI03 | P0 | 限定 Rigid adapter、独立 M/P/L/K の集計、制御試験 | PSI02 | 対応プリミティブの解析解・固定 pose の力積、非対応や部分エネルギーを適切に扱う。 |
| PSI04 | P0 | World 固定step観測フック、opt-in、完了/失敗/世代、Rigid 単一 Domain | PSI03 | before/afterの同期、失敗・catch-up・破棄・診断無効時の回帰。 |
| PSI05 | P1 | Ledger コア、区間積分、実受理両側、重複防止、部分成功 | PSI02, PSI04 | 合成の内部交換相殺、外部 reservoir、片側失敗、再試行・overflow。 |
| PSI06A | P1 | CPU SPH の M/P/K Collector、粒子質量・固定step snapshot | PSI03 | 異質量・境界・非有限・粒子生成/消滅の範囲を識別。 |
| PSI06B | P1 | SoftBody Collector、粒子質量・速度座標・拘束の所有 | PSI03 | 固定粒子の可動性と物理質量を区別、world変換、拘束/減衰の未計測。 |
| PSI06C | P1 | Thermal Collector、格子と Body の熱容量・エネルギー | PSI03 | 総熱量の定義、潜熱/化学/外部熱の欠落、被覆重複防止。 |
| PSI06D | P1 | EM Collector、電荷および対象を限定した場診断 | PSI03 | 点電荷と格子電荷の同一所有者を区別、Yee時刻・場定義を表示。 |
| PSI06E | P1 | Astro Collector、単独の Direct/BH 診断を adapter化 | PSI03 | Rigid と同一天体を重複計上しない、力/ポテンシャルの近似条件を明示。 |
| PSI07A | P1 | Fluid↔Rigid の実適用 P/L Ledger、対合力積 | PSI05, PSI06A | 適用点/原点の一致、固定・無効相手・非対称適用を検出、反作用を捏造しない。 |
| PSI07B | P1 | Soft↔Rigid の実適用 P/L Ledger、拘束・反作用 | PSI05, PSI06B | scale/clamp/作用点の実測、部分失敗、重複登録・世代不整合を判定。 |
| PSI07C | P1 | Thermal↔EM/Fluid/Body の実適用熱・仕事の選択接続 | PSI05, PSI06A, PSI06C, PSI06D | 成功した熱substepだけを記録、Joule・転送・外部reservoirを分離。 |
| PSI08 | P1 | Continuum の独立診断（線形静的・動的、有限変形静的を区別） | PSI02 | 自重反力、M/P/K/弾性U、Newmark の収束・未収束、独立基準との比較。 |
| PSI09 | P2 | 線形動的 FEM の opt-in Runtime participant と寿命・公開契約 | PSI04, PSI08 | 固定dt、同一 standalone 結果、非収束候補破棄、bind/unbind/reset。接触は非対象。 |
| PSI10A | P2 | Numerical の保存型輸送、AMR、境界、CPU/GPU比較（対応範囲のみ） | PSI02, PSI05 | 体積重み・粗細flux、独立総量・残差、GPU generation、非負性・精度を別評価。 |
| PSI10B | P2 | Math / Physics 線形解法の横断比較・採否判断 | PSI10A, PSI08 | 同じ離散問題と同じ独立残差で比較、SPD/非SPDの適用条件、時間・記憶・失敗契約。 |
| PSI11 | P2 | 統合診断・長時間/性能・Debug/Profiler、結果公開 | PSI07A/B/C, PSI06E, PSI09, PSI10A/B | 有効範囲の連成収支、未計測明示、性能予算・採取頻度、互換性と寿命の回帰。 |
| PSI12 | P2 | 終了監査・旧 G01〜G13 証拠更新、採否・次計画 | PSI11 | 全採用範囲の実行証拠、未解決・除外・別承認課題の明記。 |

図は論理依存であり、作業の一括承認や並列実装を示さない。

```mermaid
flowchart TD
    A[PSI00 基準・設計] --> B[PSI01 Snapshot / Collector]
    B --> C[PSI02 Budget]
    C --> D[PSI03 Rigid]
    D --> E[PSI04 World観測]
    E --> F[PSI05 Ledger]
    D --> G[PSI06A-E Domain計測]
    F --> H[PSI07A-C 実適用連成]
    G --> H
    C --> I[PSI08 FEM診断]
    I --> J[PSI09 FEM Runtime]
    E --> J
    F --> K[PSI10A 数値保存性]
    K --> L[PSI10B Solver比較]
    I --> L
    H --> M[PSI11 統合・性能]
    G --> M
    J --> M
    L --> M
    M --> N[PSI12 監査]
```

推奨実行順は表に沿う。PSI06A〜E と PSI07A〜C は個別に結果を確定する。PSI08 は PSI02 以降に独立検討可能だが、実装は順次承認する。採用範囲を変更した場合、依存を削除するのではなく承認済み新計画として記録する。

## 4. 将来の配置（候補）

```text
Root/Root/Raven/Physics/
├── Conservation/
│   ├── Core/                    既存 CC01、変更は必要最小限
│   ├── Diagnostics/             既存 Residual/Tolerance
│   ├── MassProperties/          既存 MP01〜03 の基盤
│   ├── Observation/             Snapshot・Collector の値型/純粋集計 (PSI01)
│   └── Balance/                 Budget・Ledger (PSI02/05)
├── RigidBodyConservation.*       Rigid adapter (PSI03)
├── Coupling/                    既存転送/反作用＋実適用報告 (PSI07)
├── Fluid/ SoftBody/ Thermal/ Electromagnetism/ Astro/
│                                各Domainの独立adapter (PSI06)
├── Continuum/                   FEMモデルと専用診断/participant (PSI08/09)
├── Numerical/                   保存型離散化・実測/比較 (PSI10)
└── Tests/                       Runtime selftests
Root/Tests/                      独立数値試験
```

Observation/Balance は新規候補であり既存の同責務型が見つかれば再利用を優先。Conservation から Domain を include する集約 module は作らない。World 側の observer は Domain 非所有で、結果のみを値として公開する。将来の ADR は PSI00 で配置・API契約を確定し、承認された文書作業として追加する。

## 5. G01〜G13 の引継ぎ

| 旧課題 | 主担当 | 終了判定の意味 |
|---|---|---|
| G01/G02 | 00〜05 | scope・所有・収支・欠落判定が採用範囲で実行確認。 |
| G03 | 03 | MP採用範囲で診断。任意mesh/複合Solver・Exact切替は対象外。 |
| G04 | 03/11 | RB06非主軸回転は再現・記録。ジャイロ変更を自動採用しない。 |
| G05 | 06A/07A | 異密度SPHの対合力を測定。修正は別マイルストーン。 |
| G06 | 06D/06E | clampとポテンシャルの整合・近似誤差。修正は別承認。 |
| G07 | 06C/06D/07C | 面仕事・Joule体積熱・適用時刻の照合。 |
| G08 | 06B/07B | scale/clamp/作用点と実受理P/Lの比較。 |
| G09 | 06C/07C | 熱容量、境界、潜熱、化学源/散逸の観測範囲。未モデル化は明示。 |
| G10 | 10A/10B | 共有面相殺、AMR被覆、実残差、CPU/GPU条件。 |
| G11/G12 | 04〜07/11 | 時刻・世代・所有者とLedgerを用い、二重集計・欠落を拒否。 |
| G13 | 12 | 今回は前提条件と未完了を記録。破壊は別計画。 |

これらは L0〜L6 の独立証拠タグを維持し、コードの存在・静的監査・個別試験の成功・連成収支の実行合格を混同しない。

## 6. 承認・品質・完了条件

- 各開始前: 最新 master SHA、対象と非対象、確定ファイル、実行コマンド、具体的なテストIDと許容値、既知リスク、停止条件を提示し承認を得る。PSI00 の結果に応じて以後のAPI名・許容値・性能予算を具体化する。
- 作業中: 変更が承認範囲を超える場合は停止、再承認。通常経路を測定のために変えない。新規ソースの Project/Filter/structure 整合を確認。
- 完了時: 基準・変更SHA、対象環境、全コマンド・終了コード・警告、P/L/E等の実測値と閾値、失敗ケース、性能・未検証を記録。該当テスト未実行は未検証。実装PRを作り停止、次のIDやmasterマージは別承認。
- 性能は無効時の追加alloc/同期/走査の有無、有効時の採取間隔、保持容量・件数上限、時間p50/p95、GPU readbackを同条件で比較。閾値は PSI00 の基準測定で承認し、未計測の数値を保証しない。
- 各採用範囲の診断結果が再現可能で、失敗・不足をPassにせず、通常経路の回帰と独立性を確認し、未解決課題を隠さない場合にのみ PSI12 の終了レビューを行う。

## 7. リスクと対策

| リスク | 回避・停止条件 |
|---|---|
| 診断値を状態の変化から作り、残差が必ずゼロになる | 独立状態採取と適用側の交換記録を分離。prefix/候補値では合格させない。 |
| 未計測、部分適用、GPU遅延をゼロにする | 量別coverage、generation、interval、理由を保持。取得不可はNotEvaluated。 |
| 既存Sceneの変更・既定COM変更 | opt-in、中心一致Legacyまたは有効ShapeCenterに限定。回帰を必須化。 |
| 物理量の意味が不一致 | 系の境界・単位・原点・エネルギー範囲・サンプル時刻を固定。 |
| FEM 非収束で状態を誤公開 | 候補stateへ計算、PCG statusと独立残差を判定してからcommit。 |
| CPU/GPUの数値差が誤認される | 精度・境界・時間刻み・データ同期・seed・計測条件を一致。ビット一致は要求しない。 |
| 過剰な共通化・性能悪化 | 採用条件を比較で決定。制御/モデル/離散化を移さない。無効時の回帰を測定。 |

## 8. 参照と次の行動

既存の [Numerical Architecture](../Architecture/NumericalArchitecture.md)、[ConservationBudget 理論仕様](../Conservation/Multiphysics/ConservationBudget.md)、[Continuumロードマップ](../../../roadmap/new/computational_science/Raven_Continuum_Roadmap.md)、[Advanced Numerical](../../../roadmap/new/computational_science/Raven_Advanced_Numerical_Roadmap.md)、[Stochastic](../../../roadmap/new/computational_science/Raven_Stochastic_Roadmap.md)、[Engine Integration](../../../roadmap/new/computational_science/Raven_Engine_Integration_Roadmap.md) を正本とし、結果の重複記録はリンクで避ける。

（計画作成時の記述。現在の次の候補は[終了監査の7.5](../Conservation/Audit/ConservationImplementationStatus.md#75-次に承認を求める候補)を参照。）次は **PSI00 の開始承認**。固定SHAの検証を実施し、既存API契約・診断対象・観測タイミング・性能基準を確定した後、PSI01 の開始票を提出する。本計画作成時点では、基準コード・既存文書・プロジェクト登録・テスト入口の静的照合のみ。新規C++、実行結果、API採用、工数/日程は未確定。
