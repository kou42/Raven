# Raven Computational Science — Master Roadmap

状態: CS0 と Phase 1〜9 の採用範囲は完了。追加診断の未達・未検証条件は Engine Integration Roadmap §8 に記録。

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

| Phase 9 | Engine Integration（中） | Phase 1–8 の採用済み成果。保留候補の実装は不要 | 各 Phase の Application と既存回帰 | 横断的な利用・依存・性能・サンプル・文書の確認 | 採用済み機能の統合回帰、依存解析、対象構成の再ビルド、未検証範囲の明示 |

## 順序と重複の扱い

- **Phase 1 と Phase 2 を先に評価する。** Graph の隣接・向き・寿命を先に定義すると、Phase 4 の topology 接続や連結性検証に同じ表現を使える。Phase 2 は Phase 3／Phase 4／Phase 5 が既存 CG の適用範囲を超える場合の共通基盤となる。SCC／coloring／partitioning は実利用の根拠が得られてから追加する。
- **Phase 3 と Phase 4 は、先に必要となる利用点を持つ側から進める。** Phase 3 は既存最適化の再実装を避け、疎・動的次元を追加する。Phase 4 は既存 homology や DDG を再利用し、cochain と作用素の契約を追加する。既存 SPD 系は CSV05 の ADR に沿って現在の solver 経路を維持する。
- **Phase 5 と Phase 6 はドメインの検証系が揃った順に進める。** XPBD／SPH と機械 FEM の結果は個別に検証する。MPM／fracture、MPC、車両、汎用推定は具体的な対象と回帰根拠が決まってから別途判断する。
- **Phase 7 と Phase 8 は基盤の利用箇所が決まれば独立して進められる。** MC／QMC、FFT／STFT、Haar／DCT の実装は既存計画に残し、確率過程やフィルタ設計などで観測された不足を対象にする。

## 既存ロードマップと層の責務

- Core の Job Group、ParallelFor、Task Graph スケジューリング、Work Stealing は [JobSystem Roadmap](../core/JobSystem_Roadmap.md) の責務。Phase 1 の Graph core は同期するアルゴリズムと読み取り表現に限り、Job の実行・キャンセル・所有は利用側に置く。
- Math の基礎、既存 CSR・CG／PCG、AD、ODE、FFT／統計は [Math Roadmap](../math/Raven_Math_Roadmap.md) の範囲。Tensor・接線、DDG、単一要素検証は [Math Geometry/Tensor Roadmap](../math/Raven_Math_Geometry_Tensor_Roadmap.md) を再利用する。
- メッシュの表現、Delaunay／Voronoi、トポロジー、homology、幾何距離、再構築は [Computational Geometry Roadmap](../geometry/Raven_Computational_Geometry_Roadmap.md) に従う。Graph や DEC への接続は Geometry 側の薄い利用層に置く。
- Grid、境界、Multigrid、AMR、流体、GPU 実行経路は [Physics Numerical Architecture Roadmap](../../docs/Physics/Roadmap/PhysicsNumericalArchitectureRoadmap.md) と [Physics 実装進捗](../../docs/Physics/Roadmap/ImplementationProgress.md) に従う。GPU 専用の検証と最適化は [GPU Compute Foundation](../rhi/Raven_GPU_Compute_Foundation_Roadmap.md) と [GPU Physics Optimization](../physics/Raven_GPU_Physics_Optimization_Roadmap.md) の範囲。Math／Foundation から Physics／Runtime への依存を作らない。

各 Phase の着手前に対象ワークロード、公開 API、ファイル、検証計画と完了条件をレビューする。未確認の機能は先にソースとテストを照合し、既存機能との重複が判明した場合は対象範囲を更新する。性能判断は固定コミットと再現可能な条件で行う。


## 共通設計・検証方針（CS-S01〜S10、2026-12-15 追補）

CS0 の完了と CSV05 の現状維持 ADR は変更しない。以下は Master の発展範囲と品質基準であり、個別実装の着手承認ではない。Phase 番号と既存優先度は維持する。

### CS-S01 — 各 Phase の構成

各詳細ロードマップに Existing Assets、Foundation（最小基盤）、Application（具体的な利用先）、Advanced Candidates（需要に応じた発展候補）、Verification、Completion Criteria を設ける。Foundation と Application の承認済み範囲を完了ゲートとし、Advanced Candidates の全実装は要求しない。既存機能は再利用し、候補は着手時に再照合する。

### CS-S02 — Numerical Quality Policy

| 項目 | 共通確認事項 |
|---|---|
| 精度 | float/double の適用範囲、スケール、絶対・相対許容誤差、ゼロ基準 |
| 入力 | 次元、退化、非有限、alias、空入力、前提条件 |
| 停止・失敗 | 収束、反復上限、破綻、残差単位と有効性、最後の有限解と検証済み解の区別 |
| 所有・実行 | 借用寿命、workspace、再入性、並行利用、割当、例外契約 |
| 再現性 | seed、入力順、浮動小数点精度、backend ごとの保証範囲 |
| 計測 | 独立参照解、誤差、反復数、時間、メモリ、割当、問題規模 |

共通の Result/Status/Tolerance 型を強制しない。新規大規模アルゴリズムでは workspace の必要性を設計時に評価する。既存 API の変更は別途承認する。

### CS-S06 — Verification Framework

解析解・製造解、独立実装との比較、不変量、property-based/metamorphic test、刻み・メッシュ収束、failure injection、統計検定、性能回帰を対象に応じて選ぶ。CSV00〜04 の fixture と計測手法を再利用する。閾値は事前固定し、失敗を隠すために緩めない。固定 SHA、compiler、構成、実行コマンド、seed、測定条件、結果を記録する。各 Phase 完了時に変更対象と依存先を MSVC x64 Debug/Release で再ビルドし、関連回帰と include 解析を実行する。未実行構成・GPU 実機等は明示する。

## 各 Phase の発展範囲

### Phase 1 — Graph（CS-S03）
- Foundation: 非所有 Graph View、頂点 ID と dense index、辺 ID と端点、有向/無向、並行辺・自己ループ、寿命・構造変更時の無効化、決定的な探索順、workspace、BFS/DFS、連結成分、DAG 整列・循環検出。循環 witness は利用要件に応じる。
- Application: Scene/glTF 階層、Geometry topology、Physics island のうち具体的な一件を選び、薄い adapter で検証する。既存所有型や Job 実行器を置換しない。
- Advanced Candidates: VertexRange/Incidence/Adjacency/EdgeList/Bidirectional/Weighted の必要最小 concept、Union Find、最短路、SCC、MST、coloring、partitioning、flow、matching、spectral graph。全 concept を初期必須にしない。
- Verification: 元表に加え ID の非連続性、無効化契約、自己ループ、入力順と計算量、adapter の結果一致。

### Phase 2 — Advanced Numerical（CS-S04）
- Foundation: 非対称系の実需要と停止契約を固定し、GMRES を第一候補として評価。restart、Modified Gram-Schmidt、再直交化、Givens rotation、左右前処理と真残差、happy breakdown、Krylov workspace を検討。
- Application: Geometry/Physics/Optimization の具体的な非対称系を選択。既存 SPD 経路は維持。
- Advanced Candidates: 下表を選択指針とし、必要性と検証根拠を得てから追加する。

| 問題の性質 | 解法候補 |
|---|---|
| SPD | CG/PCG（既存） |
| 対称不定値 | MINRES（前処理は適切な SPD 契約） |
| 非対称 | GMRES |
| 非対称・メモリ制約 | BiCGSTAB |
| 長方形最小二乗 | LSQR/LSMR（転置作用の契約が必要） |
| 疎固有値 | Lanczos（対称）/Arnoldi（一般） |

- Verification: 独立真残差、直交性、restart 境界、破綻、前処理失敗、メモリ上限、直接解との比較。

### Phase 3 — Large Scale Optimization
- Foundation: 動的次元、疎 Jacobian、既存 HVP の評価回数・メモリ・精度を計測。Newton-CG では負曲率、正則化、truncated CG、globalization を定義する。
- Application: IK、Geometry Processing、FEM の参照問題から一件選ぶ。
- Advanced Candidates: matrix-free HVP、trust region、変数・制約 scaling、疎 KKT/QP、augmented Lagrangian、SQP、ADMM/proximal。対称不定値 KKT では Phase 2 MINRES 等を需要に応じて評価。
- Verification: 目的値、勾配、KKT 残差、制約違反、rank deficiency、非凸負曲率、評価回数とピークメモリ。

### Phase 4 — DEC（CS-S05）
- Foundation: 向き付き simplicial complex、chain/cochain、boundary/coboundary、exterior derivative、Hodge star。既存 F2 homology と符号付き作用素を区別する。
- Application: 境界条件付き幾何 PDE 一件を選び既存 DDG と比較。
- Advanced Candidates: circumcentric（符号付き双対体積とメッシュ条件）、barycentric（双対構成と離散化の整合性）、Whitney/Galerkin（質量行列）を比較。codifferential、Hodge Laplacian、Hodge decomposition、体積 PDE は後続候補。
- Verification: d²=0、離散 Stokes、向き反転、Hodge star の正定値性が成立する条件、境界条件・調和形式・零空間、退化要素、解析解と収束。

### Phase 5 — Continuum（CS-S07）
- Foundation: kinematics、stress/strain、constitutive model、material tangent を shape function、quadrature、element、assembly、境界条件から分離する。最初の候補は線形弾性四面体の静的 FEM。
- Application: 小規模弾性変形。既存 XPBD と同一の物理モデルとはみなさない。
- Advanced Candidates: Neo-Hookean 等の有限変形、非線形 FEM、動的時間積分、matrix-free、粘弾性・塑性、MPM、fracture。材料モデルの再利用は応力尺度・状態変数・接線契約を照合する。
- Verification: patch test、剛体運動（線形微小ひずみでは微小回転、有限変形では有限回転）、内力釣合い、接線有限差分、メッシュ/時間収束。

### Phase 6 — Control
- Foundation: 一つの制御対象の状態・入力・観測・刻み・飽和を固定。P/PI/PD/PID または状態空間から必要なものを選ぶ。
- Application: Camera、Character、Joint/Ragdoll の一件。
- Advanced Candidates: anti-windup、安定性、Kalman、LQR、iLQR/DDP、MPC、SO(3)/Quaternion 誤差による回転制御。
- Verification: ステップ応答、飽和、外乱、欠測、刻み変更、安定性、既存挙動。

### Phase 7 — Stochastic
- Foundation: Markov chain または Brownian/Ornstein-Uhlenbeck 等の参照過程と seed 契約。
- Application: 具体的な procedural generation、Rendering、物理確率モデルの一件。
- Advanced Candidates: Euler-Maruyama、Milstein（適用条件を明記）、MCMC、Gaussian Process。
- Verification: 理論平均・分散、信頼区間、試行数、SDE では strong/weak convergence を区別し、strong 比較では同じ Brownian path を使用する。

### Phase 8 — Advanced Signal
- Foundation: 入力形式、境界、遅延を固定し、FIR/IIR 設計または resampling/streaming の一件を選ぶ。
- Application: Audio、Animation、Ocean、画像または計測信号の一件。
- Advanced Candidates: windowed sinc、Butterworth/Chebyshev、biquad/SOS、polyphase/Lanczos、PSD/Welch、Daubechies、overlap-add/save、batched GPU FFT。
- Verification: impulse/DC/周波数応答、IIR 安定性、alias、ブロック境界、状態保持、遅延、ブロックサイズ変更時の許容誤差内一致。

### Phase 9 — Engine Integration（CS-S09）

各 Phase の Application で統合を先行し、最後に採用済み機能のみ横断確認する。Graph→Scene/Job/Render、Numerical→Physics/Geometry、Optimization→IK/FEM/Geometry、DEC→Surface/Field、Continuum→FEM、Control→Character/Ragdoll、Stochastic→Rendering/Procedural、Signal→Audio/Animation/Ocean は候補であり全接続を要求しない。既存ロードマップの所有責務を維持する。完了条件は採用済み利用点の回帰、依存・API・性能の整合、サンプルと文書、保留事項の明示。Phase 9 の開始も個別承認を要する。

## 保留事項と再評価条件（CS-S08、CS-S10）

| 項目 | 状態・再評価条件 |
|---|---|
| Solver adapter | CSV05 保留。製品の相互運用呼出と SPD 保証元が明確になった時 |
| Math workspace | CSV05 保留。実ワークロードで割当が制約となった時 |
| 共通演算核 | CSV05 保留。同条件で効果を実測し既存失敗契約を維持できる時 |
| Solver 失敗契約 | CSV02 の再現事項は Solver Results の扱いを維持。新規 solver の契約設計時に参照し、既存 API 修正は別途承認 |
| HandlePool/WeakHandle | Core/Containers の保守候補。独立ヘッダーのコンパイルと include 順を確認 |
| AllocationMeasurement | Core/Diagnostics と UI/Editor の保守候補。所有プロジェクトと単体リンクを確認 |
| 依存解析 | 各 Phase 完了時に固定 SHA で再実行。静的 include と ProjectReference/リンクを区別 |
| CSV 完了記録 | Completion Roadmap の実績区分を参照。完了は全候補実装や全構成検証を意味しない |

各 Phase の採用結果と保留事項は以下の実施記録を参照する。

Phase 1 詳細設計・実装計画: [Graph Theory Roadmap](Raven_Graph_Theory_Roadmap.md)（GT00〜05 実装済み。GT05 の回帰・計測・未検証範囲は同 §13）。

Phase 2 詳細設計・実装計画: [Advanced Numerical Roadmap](Raven_Advanced_Numerical_Roadmap.md)（AN00〜AN03 実装済み。確定設計は [AN00 Baseline](Raven_Advanced_Numerical_AN00_Baseline.md)、回帰・計測・未検証範囲は同 §11）。

Phase 3 詳細設計・実装計画: [Large Scale Optimization Roadmap](Raven_Large_Scale_Optimization_Roadmap.md)（LO00〜LO04 実施済み、Phase 3 完了。確定設計は [LO00 Baseline](Raven_Large_Scale_Optimization_LO00_Baseline.md)、LO01〜LO04 の記録と回帰・計測・未検証範囲は同 Roadmap §9〜§12。Advanced Candidates は LA00 の計測、LA01 の trust region 型 Newton-CG、LA02 の前処理付き trust region 型、LA03 の変数 scaling、LA04 の CVT での比較を実施、同 §6・§13〜§17）。

Phase 4 詳細設計・実装計画: [DEC Roadmap](Raven_DEC_Roadmap.md)（DE00〜DE04 実施済み、Phase 4 完了。確定設計は [DE00 Baseline](Raven_DEC_DE00_Baseline.md)、DE01〜DE04 の記録と回帰・計測・未検証範囲は同 Roadmap §9〜§12。Advanced Candidates は計画 DA00 を [DA00 Baseline](Raven_DEC_DA00_Baseline.md) と同 §6・§13 に記録。DA01（circumcentric ⋆0）、DA02（barycentric ⋆1）、DA03（Whitney/Galerkin 質量行列）、DA04（codifferential と 1-form の Hodge Laplacian）、DA05（1-form の Hodge 分解）、DA06（TetMesh からの 3 次元複体）、DA07（3 次元 Hodge star と体積 Poisson）を実施、同 §14〜§20。Advanced Candidates の計画 DA00〜DA07 は完了）。

Phase 5 詳細設計・実装計画: [Continuum Roadmap](Raven_Continuum_Roadmap.md)（CM00〜CM05 実施済み、Phase 5 完了（完了の定義は同 Roadmap §7。時間積分と時間刻みの収束は Advanced Candidates で扱う）。確定設計は [CM00 Baseline](Raven_Continuum_CM00_Baseline.md)、CM01〜CM05 の記録と回帰・計測・未検証範囲は同 Roadmap §9〜§13。Advanced Candidates は計画 CA00 を [CA00 Baseline](Raven_Continuum_CA00_Baseline.md) と同 §6・§14 に記録。CA01〜CA06 は同 §15〜19 に実施記録を掲載）。

Phase 6 詳細設計・実装計画: [Control Roadmap](Raven_Control_Roadmap.md)（CT00 は PR #568 でマージ済み。CT01〜CT05 の実装・検証記録は同 §9〜§10。確定設計は [CT00 Baseline](Raven_Control_CT00_Baseline.md)。Advanced Candidates CTA01〜CTA07 は同 §12 に実施記録を掲載）。

Phase 6 Advanced Control: [CTA00 Baseline](Raven_Control_CTA00_Baseline.md) は PR #570 でマージ済み。CTA01〜CTA07 の実装・数値検証・CPU Runtime 回帰・依存確認は [Control Roadmap](Raven_Control_Roadmap.md) §12、未検証範囲は同 §12.5。

Phase 7 詳細設計・実装計画: [Stochastic Roadmap](Raven_Stochastic_Roadmap.md)（ST00 は PR #572 でマージ済み。ST01〜ST05 の実装・数値検証・CPU 回帰・依存監査・性能・未検証事項は同 §8。確定設計は [ST00 Baseline](Raven_Stochastic_ST00_Baseline.md)。Advanced Candidates の実装・検証は同 §10）。

Phase 7 Advanced Stochastic: [詳細計画](Raven_Stochastic_Roadmap.md#9-advanced-実装計画sta00sta08) と [STA00 Baseline](Raven_Stochastic_STA00_Baseline.md) に STA01〜STA08 の契約・対象ファイル・数値試験・GPU 実機検証条件を定義。STA01〜STA08 は一括承認に基づき実装・CPU/GPU検証・性能計測・依存監査を実施し、結果を同 Roadmap §10 に記録。

Phase 8 詳細設計・実装計画: [Advanced Signal Roadmap](Raven_Advanced_Signal_Roadmap.md)、[SG00 Baseline](Raven_Advanced_Signal_SG00_Baseline.md)。SG01〜SG06 の FIR/IIR、rational resampling、streaming、2ch計測信号 Application、CPU検証と性能条件を定義。SG00 は PR #576 でマージ済み。SG01〜SG06 の実装・CPU検証・性能・依存監査・未検証事項は同 Roadmap §7。

Phase 8 Advanced Signal: [詳細実装計画](Raven_Advanced_Signal_Roadmap.md) §8、[SGA00 Baseline](Raven_Advanced_Signal_SGA00_Baseline.md)。SGA01〜SGA08 の高度FIR/IIR、rate変換、Welch/DWT、FFT畳み込み、CPU/GPU高速化と Animation Application の契約・固定試験を定義。SGA01〜SGA08 の実装・検証・性能実績および追加検証事項は同 Roadmap §9。

Phase 9 詳細設計・実装計画: [Engine Integration Roadmap](Raven_Engine_Integration_Roadmap.md)、[EI00 Baseline](Raven_Engine_Integration_EI00_Baseline.md)。PR #579 マージ後の master 616ed935db16b13d64d876b1dd759915624f10ca を基準に EI01〜EI10 の統合検証、性能・依存監査、利用例・完了条件を定義。EI00 は PR #580 でマージ済み。EI01〜EI10 は一括承認に基づく統合fixture・横断runner・CPU/GPU/Runtime検証・性能測定・依存監査・利用ガイドを同Roadmap §7に記録。PR #581 マージ後の追加検証と採用範囲の完了判定は同 §8。

## Computational Science の完了記録

CS0 と Phase 1〜9 の採用範囲を完了とする。各分野の既存利用経路を横断的に検証し、[Engine Integration Roadmap §8](Raven_Engine_Integration_Roadmap.md) に基準との性能比較、GPU復旧、実Asset接触試験と残課題を記録した。通常重力下の自由Ragdollは速度・位置の診断上限を超えた。GUIでの関節motor操作、他GPUベンダー、全性能条件の対比較、集約runnerの単一完走は未確認。全条件の合格判定は保留する。未採用の発展候補は各分野の再評価条件を維持する。
