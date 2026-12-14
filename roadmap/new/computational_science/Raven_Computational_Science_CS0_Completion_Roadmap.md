# Raven Computational Science — CS0 Completion Roadmap

作成日: 2026-12-13
状態: CSV00〜07 完了。CS0 の完了と Master Roadmap の採用はユーザー承認済み。
根拠: [CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)（追加コミット 8d84a62c0f12f09f0ccba9f3712033b2810abb8d）

## 1. 目的と範囲

Math / Physics の既存 CG・PCG を同一問題で検証し、相互運用の必要性を定量的に判断する。その後 Graph / Control / Continuum の残存調査と CS03–07 の完了判定を行い、CS08 Master Roadmap を確定する。
既存 Math、Geometry、Physics のロードマップを優先し、重複実装を避ける。Solver の強制統合、新規汎用解法、GPU 最適化は本計画の対象外。C++23、既存命名・ビルド規約に従う。各 Phase の実装開始は承認後とする。

## 2. 実装順序

| Phase | 内容 | 依存 | 成果物 | 状態 |
|---|---|---|---|---|
| CSV00 | 基準固定・共通 SPD fixture | CS0 Baseline | fixture、基準実行ログ | 完了 |
| CSV01 | CG / PCG 数値比較 | CSV00 | cross-solver 回帰 | 完了 |
| CSV02 | 残差・停止・失敗契約 | CSV01 | 契約表、異常系回帰 | 完了 |
| CSV03 | Operator Apply 回数 | CSV02 | 計測表 | 完了 |
| CSV04 | Workspace・割当計測 | CSV03 | cold/warm benchmark | 完了 |
| CSV05 | 相互運用設計・最小実装 | CSV04 | ADR、現状維持を採用 | 完了 |
| CSV06 | 残存調査・依存解析 | CSV05 | CS0 Baseline 更新 | 完了 |
| CSV07 | CS0 完了判定・Master 確定 | CSV06 | Master Roadmap | 完了 |

CSV00〜05 の実行結果は [Solver Results](Raven_Computational_Science_CS0_Solver_Results.md)、CSV06〜07 の根拠は [CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md) を参照。

CSV は本資料内の仮 ID。既存 CS03–08 や NA1–6 を置換しない。

## 実績区分（2026-12-15 追補）

以下の CSV00〜06 のチェックリストは当初計画の履歴として保持する。未チェックは未着手を意味しない。実績の判定は次表とリンク先の実行記録を優先する。個別 assertion や全構成の実行を確認していない項目を一律に完了へ変更しない。

| Phase | 実施済み | 保留・対象外・検証限界 |
|---|---|---|
| CSV00 | 基準記録、共通 SPD fixture、参照解と既存回帰 | 純 Neumann 系は対象外 |
| CSV01 | CG/PCG の通常112件と悪条件系の比較 | 全問題・全精度の保証ではない |
| CSV02 | 入力・停止・失敗注入と契約差の記録 | Math の失敗診断優先順位変更、Physics の無効残差 API 変更は保留 |
| CSV03 | Apply 計数、Release 時間計測 | 残差頻度を揃えるための製品変更は対象外。現行契約で比較 |
| CSV04 | cold/warm/resize 実割当、独立 workspace 並行検証 | 同一 workspace 共有は対象外。Math workspace 拡張は保留 |
| CSV05 | A〜D の ADR、現状維持採用、関連回帰再実行 | adapter、workspace、共通核の製品実装は保留 |
| CSV06 | 残存領域の本文・テスト照合、固定 SHA include 解析、関連回帰 | 未確認機能、全 assertion、全構成再ビルド、GPU 実機、単体リンクは後続候補または未検証 |
| CSV07 | 完了判定、Master 採用 | 各 Phase の実装は別途承認 |

詳細な条件・数値・例外は [Solver Results](Raven_Computational_Science_CS0_Solver_Results.md)、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)、[Include Analysis](Raven_Computational_Science_CS0_Include_Analysis.md) を参照。保留の再評価条件は [Master Roadmap](Raven_Computational_Science_Roadmap.md) にも記載する。CS0 の完了判定は変更しない。

## 3. CSV00 — 共通 SPD fixture

- [ ] 実装対象 commit SHA、作業ツリー、MSVC バージョン、CPU、構成、既存テスト入口を記録。
- [ ] MathExpansionPhase3Tests、PhysicsFieldSelfTests、scripts/test-windows-math.ps1、プロジェクト登録を確認し、既存テストを基準実行。
- [ ] 同一の A、b、初期 x、対角、既知解を提供するテスト専用 fixture を作成。製品 Math から Physics への依存は禁止。
- [ ] 1×1、対角、非対角 3×3 SPD、三重対角 Poisson、2D/3D Dirichlet Poisson、seed 固定の A=B^T B+λI を用意。純 Neumann 系は nullspace 処理なしに SPD と扱わない。
- [ ] b=A*x_exact を独立した参照演算で生成。小規模は dense 直接解法でも照合。格納型と演算子型を区別。
- [ ] 零初期値・非零初期値・既知解から開始するケースを用意。
- [ ] テスト専用 operator は GetSize/Apply/GetDiagonal/IsSymmetricPositiveDefinite を提供し、同じ行列を両 API へ渡す。
完了条件: 全 fixture の SPD 根拠、参照解、seed、次元、境界条件が記録され、既存基準の成功または既知失敗が明示される。

## 4. CSV01 — 数値比較

- [ ] double の Math CG/PCG、Physics CG/Jacobi PCG を同一 fixture で比較。Math float は別回帰。
- [ ] PCG は同じ対角から M^-1 を構成。Physics Jacobi 単独は参考として別記。
- [ ] b≠0 では Math tolerance=t、Physics relTol=t/absTol=0 とする。b=0 は Math tolerance=t、Physics absTol=t とする。停止規則が一致する範囲を明記。
- [ ] 反復数、独立真残差 L2、相対残差（b=0 は N/A）、相対解誤差、有限性を記録。
- [ ] 初期目標 t=1e-8、真残差は丸めを考慮した t の1.01倍以内を候補とする。解誤差は条件数・参照精度に応じた fixture 別閾値を事前設定。反復数・bitwise 一致は要求しない。
- [ ] ill-conditioned 系は収束不能も契約に従って評価し、無理に成功扱いしない。
完了条件: 全正常系で期待 status と独立残差を確認。差異は数値契約に基づき説明される。

## 5. CSV02 — 契約・異常系

- [ ] status 対応表を作成。Converged、IterationLimit、InvalidInput、Breakdown のほか OperatorFailure、PreconditionerFailure、RequiresPositiveDefinite の非対称性を保持。
- [ ] 空系、次元不一致、rhs/solution alias、NaN/Inf、無効 tolerance、零 RHS、初期収束、反復上限、非 SPD、零/負/非有限対角、operator failure、preconditioner failure を検証。
- [ ] failure injection は呼出回数指定とし、初回・探索方向・候補解・終了時再測定を区別。
- [ ] Math の終了時残差再測定による status 上書き可能性、Physics InvalidInput の残差既定値0を検証。再現前に不具合と断定しない。
- [ ] 失敗時の最後の有限解／最後の検証済み解、入力保持、残差の有効性を別々に検査。
- [ ] 仕様差と欠陥を分類。欠陥修正は独立コミット・回帰付きとし、既存 API 変更は承認を得る。
完了条件: 全ケースに期待結果・実測結果・根拠があり、未解決の重大欠陥が残らないか明示的に保留される。

## 6. CSV03 — Operator 計測

- [ ] test-only counting operator で Apply、GetDiagonal、前処理呼出を計数。失敗呼出も区別。
- [ ] 初期残差、反復中、真残差再測定、再始動を可能な範囲で分類。独立検証用 Apply は solver 計数に含めない。
- [ ] 現行契約で比較し、残差評価頻度を揃えた実験は別の参考計測とする。製品アルゴリズムを計測のために変更しない。
- [ ] n=64/512/4096/32768 を初期候補とし、三重対角と格子演算子を分ける。時間・メモリ上限を事前設定。
- [ ] Release、同一 compiler flags、同一初期値、交互実行、warmup 1回以上、計測 11回の中央値とばらつき。カウンタ有無で時間測定を分離。
完了条件: 問題ごとの反復数、Apply 総数、反復当たり Apply、残差、時間を再現可能な表に保存。速度だけで優劣を決めない。

## 7. CSV04 — Workspace / allocation

- [ ] Math の solve 内4 vector と Physics の再利用 buffer の容量・確保を確認。
- [ ] cold（初回）、warm（同サイズ反復）、resize（増減）の3ケース。
- [ ] allocation count、allocated bytes、peak live bytes（測定可能なら）、workspace capacity、setup/solve/total 時間を分離。容量推定と実測割当を混同しない。
- [ ] fixture、ログ、参照解、前処理構築の割当は solver と分離。計測器自体の影響を確認。
- [ ] Math workspace overload の必要性を判断。必要なら既存 overload を維持し、所有権・再入性・並行利用・resize failure を定義。
- [ ] 同一 workspace の並行利用は契約で許可しない限り禁止。異なる workspace での並行利用を検証。
完了条件: cold/warm の定量比較と導入判断が記録される。割当ゼロは対象経路で測定してから主張する。

## 8. CSV05 — 相互運用設計

- [ ] GetSize/Apply を最小契約候補とし、対角・SPD 宣言を追加 capability として扱う。
- [ ] Math から Physics への依存を作らない。Physics 側 adapter は非所有、寿命・alias・例外・失敗契約を明示。
- [ ] 長方形 CSR や SPD 未保証の演算子を無条件に CG に渡さない。
- [ ] 残差の絶対/相対単位、ゼロ RHS、無効残差、status の情報損失を明示。無理な enum 共通化を避ける。
- [ ] 選択肢 A: 現状維持、B: adapter のみ、C: Math workspace 拡張、D: 純粋演算核抽出を比較し ADR に記録。D は効果が実測され、回帰が維持される場合のみ別途承認。
- [ ] 必要と判断された最小変更のみ実装し、CSV00–04 を再実行。
完了条件: 採用/不採用の理由、依存方向、互換性、性能結果が承認される。Grid、境界条件、Multigrid、Jobs、RHI/GPU は Physics 側に維持。

## 9. CSV06 — 残存調査

- [ ] Graph: JobSystem、SceneGraph、glTF hierarchy、Animation、Geometry topology、Physics island、RHI の依存管理を本文確認。DAG、BFS/DFS、Union Find、SCC、最短路、coloring、partitioning を既存/部分/未確認に分類。
- [ ] Control: camera、vehicle、character、joint motor、ragdoll、animation の feedback/PID、state space、estimation、trajectory を確認。
- [ ] Continuum: SoftBody、FEM、material、Tensor、Fluid の strain/stress、constitutive model、tangent、assembly、time integration、MPM/fracture を確認。
- [ ] Numerical/Optimization/DEC/Stochastic/Signal の既存 API とテスト assertion を候補アルゴリズム単位で照合。未確認を未実装としない。
- [ ] 固定 commit の tracked source と project items を基に include graph を作成。条件付き include、外部依存、生成ファイルの扱いを記録し、循環と禁止依存を確認。
- [ ] CS0 Baseline に source path/symbol、test path/assertion、実行結果、重複、gap、優先度、依存先を追記。
完了条件: CS03–07 の対象範囲が明確で、未確認事項は理由・担当候補・後続計画を持つ。重大な未確認は CS0 gate を閉じない。

## 10. CSV07 — Master Roadmap

- [x] CS03 実装対応表、CS04 責務・契約、CS05 テスト/benchmark、CS06 重複、CS07 依存の完了条件を確認。
- [x] MSVC x64 Debug/Release の既存 Math/Geometry/Physics 回帰と cross-solver テストを実行。構成依存の未検証範囲を CS0 Baseline に記録。
- [x] 既存ロードマップとの重複を除外し、Graph、Advanced Numerical、Large Scale Optimization、DEC、Continuum、Control、Stochastic、Advanced Signal の順序を再評価。
- [x] [Master Roadmap](Raven_Computational_Science_Roadmap.md) に各 Phase の依存、成果物、検証条件、既存資産、優先度を記載。
- [x] ユーザー承認を得て CS0 の完了と Master Roadmap の採用を記録。

## 11. 成果物・配置候補

- Root/Tests/LinearSolverCrossValidationTests.cpp
- Root/Tests/LinearSolverCrossValidationBenchmarks.cpp
- Root/Tests/Support/LinearSolverFixture.h
- roadmap/new/computational_science/Raven_Computational_Science_CS0_Baseline.md（更新）
- roadmap/new/computational_science/Raven_Computational_Science_CS0_Solver_Results.md（環境、表、ログ参照、ADR）
- roadmap/new/computational_science/Raven_Computational_Science_Roadmap.md（CSV07）

テスト配置・リンク方法は CSV00 で確定。Physics Runtime を必要とするテストを Foundation-only テストに無理に登録しない。既存 self-test 経路を利用する選択肢も検討する。

## 12. 共通完了条件

各 Phase で source commit、変更ファイル、実行コマンド、構成、結果、未検証項目、次の作業を記録する。数値閾値・サイズ・計測回数は初期提案であり CSV00 で承認・固定する。テスト失敗を隠すために閾値を緩めない。既存 API と回帰を維持し、性能改善は同条件で測定する。

CSV05 で既存 Solver の現状維持を採用した。CSV07 で CS0 を完了と判定し、ユーザー承認に基づいて Master Roadmap を採用した。
