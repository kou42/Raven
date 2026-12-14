# Raven Computational Science — Master Roadmap

状態: CSV07 完了。ユーザー承認済みの Master Roadmap。各 Phase の実装は個別の着手承認後に開始する。

判定基準 `29cb87a8d787733e7f43c2031cf545e2ef92d881`（CSV06 マージ後の `master`）。

このロードマップは横断的に追加する候補を管理する。既存 Math・Geometry・Physics の計画と製品 API を優先し、それぞれの実装済み機能を再利用する。CS0 の根拠は [CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)、[Solver Results](Raven_Computational_Science_CS0_Solver_Results.md)、[include 依存解析](Raven_Computational_Science_CS0_Include_Analysis.md) に置く。

## Phase 構成

優先度「高」は、下流で再利用する契約や参照実装を先に固定する候補。「中」は対象ワークロードを確定してから実装を選ぶ候補。ここでの番号は識別子。依存欄で明記した条件を満たし、各 Phase の着手承認を得た順に進める。

| Phase | 分野・優先度 | 依存 | 既存資産 | 成果物 | 検証条件 |
|---|---|---|---|---|---|
| Phase 1 | Graph（高） | CS0 | Scene／glTF 階層、Geometry 内部の Union Find、DDG の最短路、Core JobSystem | 非所有の読み取り Graph View と頂点・辺の同一性規約。BFS／DFS、無向連結性、DAG 整列と循環検出の参照実装 | 空・孤立・並行辺・循環・無向連結成分で期待結果を検証。入力順、所有、探索の決定性と計算量を記録 |
| Phase 2 | Advanced Numerical（高） | CS0、Math の CSR／matrix-free | CSR／block CSR、dense 分解、CG／PCG、Physics の Poisson／Multigrid | 具体的な非対称線形系を選び、残差と停止契約を定義。最初の非対称解法は GMRES を候補とし、適否を実測で決める | 小規模の直接解との照合、真残差、反復上限、破綻、前処理失敗を検証。代表疎行列でメモリと時間を記録 |
| Phase 3 | Large Scale Optimization（高） | CS0、既存 AD／HVP。反復線形解法の追加が必要な場合は Phase 2 | Newton、BFGS／L-BFGS、Gauss–Newton／LM、既存 KKT、AD／HVP | 動的次元の参照問題と計測を先行し、matrix-free Newton-CG や疎な拘束系を需要順に評価 | 既知解・有限差分との照合、目的値と制約残差、停止・rank deficiency、時間・ピークメモリを検証 |
| Phase 4 | DEC（高） | CS0、既存 Geometry topology／DDG。必要な接続契約に Phase 1、新規求解には Phase 2 | HalfEdge／QuadEdge、位相境界・homology、cotangent・lumped mass・heat distance | 向き付き incidence／cochain・離散外微分・Hodge star の最小構成と、境界条件付きの1つの幾何 PDE | 境界の境界または外微分の二重作用がゼロ、向き反転の符号、定数零空間、境界・退化要素、既存 cotangent または解析解との比較 |
| Phase 5 | Continuum（中） | CS0、既存 Tensor／Geometry。組立方針に応じて Phase 2。DEC は選んだ離散化が要求する場合 | XPBD、MAC／SPH、Tensor 接線作用、単一四面体と試験用構成則 | 対象を小規模弾性問題1件に固定し、材料・要素・全体組立・時間積分の境界と参照結果を定義 | パッチテスト、剛体並進・回転、内力の釣合い、有限差分による接線、メッシュ／時間刻みの収束を検証 |
| Phase 6 | Control（中） | CS0、Math の行列・積分。拘束付き最適制御は Phase 3 に依存 | カメラ入力、Character の速度制御と軌道予測、Ragdoll 制約、Animation 遷移 | 一つの対象に対し、状態・入力・観測・刻みを固定した制御器と決定的な実験。PID／状態空間／推定器は対象の必要性で選ぶ | ステップ応答、入力飽和、刻み変更、欠測または無効入力、安定性と既存挙動への影響を確認 |
| Phase 7 | Stochastic（中） | CS0、Math の RNG／統計／ODE。適応的な確率積分は必要になった時点で Phase 2 と照合 | PCG32／Xoshiro、分布、MC／QMC、統計・回帰 | 最初の確率過程または SDE の評価系と参照分布。MCMC は別の需要候補 | 固定 seed の再現、理論平均・分散、刻みを変えた誤差、信頼区間または試行数を明記。乱数の完全一致は RNG の既存契約に限定 |
| Phase 8 | Advanced Signal（中） | CS0、Math/Signal。新規線形解法が必要になった時点で Phase 2 と照合 | FFT／ND、STFT、基本フィルタ、Haar／DCT | 用途を限定した FIR／IIR 設計または resampling・streaming の計画。最初に入力形式と境界・遅延契約を決める | インパルス・DC・周波数応答・alias 抑制、ブロック境界、オフライン参照と逐次処理の一致、遅延／計算量を検証 |

## 順序と重複の扱い

- **Phase 1 と Phase 2 を先に評価する。** Graph の隣接・向き・寿命を先に定義すると、Phase 4 の topology 接続や連結性検証に同じ表現を使える。Phase 2 は Phase 3／Phase 4／Phase 5 が既存 CG の適用範囲を超える場合の共通基盤となる。SCC／coloring／partitioning は実利用の根拠が得られてから追加する。
- **Phase 3 と Phase 4 は、先に必要となる利用点を持つ側から進める。** Phase 3 は既存最適化の再実装を避け、疎・動的次元を追加する。Phase 4 は既存 homology や DDG を再利用し、cochain と作用素の契約を追加する。既存 SPD 系は CSV05 の ADR に沿って現在の solver 経路を維持する。
- **Phase 5 と Phase 6 はドメインの検証系が揃った順に進める。** XPBD／SPH と機械 FEM の結果は個別に検証する。MPM／fracture、MPC、車両、汎用推定は具体的な対象と回帰根拠が決まってから別途判断する。
- **Phase 7 と Phase 8 は基盤の利用箇所が決まれば独立して進められる。** MC／QMC、FFT／STFT、Haar／DCT の実装は既存計画に残し、確率過程やフィルタ設計などで観測された不足を対象にする。

## 既存ロードマップと層の責務

- Core の Job Group、ParallelFor、Task Graph スケジューリング、Work Stealing は [JobSystem Roadmap](../JobSystem_Roadmap.md) の責務。Phase 1 の Graph core は同期するアルゴリズムと読み取り表現に限り、Job の実行・キャンセル・所有は利用側に置く。
- Math の基礎、既存 CSR・CG／PCG、AD、ODE、FFT／統計は [Math Roadmap](../Raven_Math_Roadmap.md) の範囲。Tensor・接線、DDG、単一要素検証は [Math Geometry/Tensor Roadmap](../Raven_Math_Geometry_Tensor_Roadmap.md) を再利用する。
- メッシュの表現、Delaunay／Voronoi、トポロジー、homology、幾何距離、再構築は [Computational Geometry Roadmap](../Raven_Computational_Geometry_Roadmap.md) に従う。Graph や DEC への接続は Geometry 側の薄い利用層に置く。
- Grid、境界、Multigrid、AMR、流体、GPU 実行経路は [Physics Numerical Architecture Roadmap](../../../docs/Physics/Roadmap/PhysicsNumericalArchitectureRoadmap.md) と [Physics 実装進捗](../../../docs/Physics/Roadmap/ImplementationProgress.md) に従う。GPU 専用の検証と最適化は [GPU Compute Foundation](../Raven_GPU_Compute_Foundation_Roadmap.md) と [GPU Physics Optimization](../Raven_GPU_Physics_Optimization_Roadmap.md) の範囲。Math／Foundation から Physics／Runtime への依存を作らない。

各 Phase の着手前に対象ワークロード、公開 API、ファイル、検証計画と完了条件をレビューする。未確認の機能は先にソースとテストを照合し、既存機能との重複が判明した場合は対象範囲を更新する。性能判断は固定コミットと再現可能な条件で行う。
