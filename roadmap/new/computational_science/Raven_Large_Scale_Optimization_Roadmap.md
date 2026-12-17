# Raven Large Scale Optimization Roadmap — Phase 3

2026-12-16 / LO00 設計（文書のみ）。2026-12-16 / LO00〜LO04 実施済み（Phase 3 完了）。LO01〜LO04 は Linux g++/clang と MSVC x64 Debug/Release で実行（§12）。2026-12-16 / Advanced Candidates の LA00（無拘束系の計測のみ）実施（§13）、LA01（trust region 型 Newton-CG）実施（§14）。
根拠: [Master](Raven_Computational_Science_Roadmap.md) Phase 3（L17、L92〜96）、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)、[Advanced Numerical Roadmap](Raven_Advanced_Numerical_Roadmap.md)（Phase 2）。
確定設計は [LO00 Baseline](Raven_Large_Scale_Optimization_LO00_Baseline.md) を正とし、本書と相違する場合は Baseline を優先する。

## 0. 開始条件

| Master の依存（L17） | 確認した事実 |
|---|---|
| CS0 | Master L3「CSV07 完了」 |
| 既存 AD／HVP | `AutoHessianVectorProduct`（Math/AutomaticDifferentiation/AutoDifferentiation.h:62）、`ReverseGradient`（同 Reverse/ReverseGradient.h:19） |
| 反復線形解法（必要な場合 Phase 2） | AN00〜AN03（PR 533）、AC00〜AC07（PR 534、PR 535）がマージ済み。Advanced Numerical Roadmap §7 の完了条件（AN00〜AN03 と Application 1 件） |

Master L29 は Phase 3 と Phase 4 を「先に必要となる利用点を持つ側から進める」とする。2026-12-16 にユーザーが Phase 3 の LO00 を承認した。

## 1. Existing Assets

基準 SHA `4a39057403f413a5902f27534252b08a69e5d70b` の公開ヘッダーと呼出箇所を確認した。全実装の再監査ではない。

| 既存資産 | 確認した内容 | Phase 3 での扱い |
|---|---|---|
| Math/Numerical/Optimization/GradientOptimizer.h | `GradientDescent`、`NewtonMinimize`（修正 Cholesky、Armijo）、`BFGS`、`LBFGS<History>`、`ProjectedGradient`。すべて `DenseVector<T, N>`（コンパイル時固定次元 N）（L13〜39） | 変更しない。小規模 N の独立参照に使う |
| Math/Numerical/Optimization/OptimizationResult.h | `OptimizationResult<T, N>`（値、目的値、勾配ノルム、反復・関数・勾配評価回数、`IterativeStatus`） | 評価回数の数え方を新規結果型でも揃える。既存型は変更しない |
| Math/Numerical/Optimization/LineSearch.h | `ArmijoLineSearch`（L24）、`WolfeLineSearch`（強 Wolfe、L31）。固定次元 N | 判定式と既定定数を新規の動的次元版で踏襲する。既存関数は変更しない |
| Math/Numerical/Optimization/LeastSquaresOptimizer.h | `GaussNewton`（Householder QR）、`LevenbergMarquardt`（Cholesky）。固定次元 N、M | Phase 3 の初期範囲外。Phase 2 の LSQR/LSMR（KrylovLeastSquares.h）による大規模 Gauss–Newton は Advanced Candidates |
| Math/Numerical/IterativeStatus.h | Converged / MaxIterations / SingularMatrix / LineSearchFailed / NonFinite / InvalidArgument / StepSizeUnderflow | 既存列挙は変更しない（CS-S02）。新規状態型の要否は Baseline §3 |
| Math/AutomaticDifferentiation/AutoDifferentiation.h | 前進モード `AutoGradient`（N 回評価）、`AutoHessian`（N(N+1)/2 回）、`AutoHessianVectorProduct`（N 回評価、H を格納しない）。すべて固定次元 N | HVP の評価回数・精度を LO01 で計測する独立参照 |
| Math/AutomaticDifferentiation/Reverse/ReverseGradient.h | 逆モード勾配（1 回評価 + 1 回逆伝播）、`Tape<T>` 再利用可。固定次元 N | 勾配評価の参照として LO01 で計測する |
| Math/Numerical/Nonlinear/Constraint.h | dense `BuildKKTMatrix`（L37）、`SolveKKTSystem`（部分ピボット LU、L43）、`SolveLagrangeMultiplier`（L68）。固定次元 N、M | 変更しない。疎 KKT は Advanced Candidates |
| Math/Numerical/LinearAlgebra/MatrixFreeSolver.h/.inl | `MatrixFreeOperator`、`SolveMatrixFreeCG/PCG`、`MatrixFreeJacobi`。PCG は曲率 pᵀAp ≤ 0 で `Breakdown` を返して終了する（MatrixFreeSolver.inl:163〜166）。負曲率方向は結果に含まれない | Newton-CG の truncated CG は既存 PCG を流用せず新規に実装する（負曲率方向を返す必要があるため）。既存 CG/PCG は変更しない |
| Math/Numerical/LinearAlgebra/{Gmres,BiCGStab,Minres}Solver.h、KrylovLeastSquares.h | Phase 2 の Krylov 解法 | 対称不定値 KKT（MINRES）等で需要が出た時点で使う（Master L95） |

### 動的次元の最適化を行う既存呼出箇所

`GradientDescent`、`NewtonMinimize`、`BFGS`、`LBFGS`、`ProjectedGradient`、`GaussNewton`、`LevenbergMarquardt`、`SolveKKTSystem` を Root/Root/Raven 全体で検索した結果、Math の外からの呼出はなかった。Math を使わずに動的次元の最適化を自前で行う箇所として次の 3 件を確認した。

| 箇所 | 内容 |
|---|---|
| Geometry/Sampling/Sampling.cpp:333 `OptimizeCvt2D` | CVT エネルギー最小化。`CvtMethod::LBFGS` は履歴 8 組の自前 L-BFGS（L286 の注記「Math::LBFGS の固定長 DenseVector に対し、ここでは実行時の site 数で二重ループ再帰を行う」）と Armijo 後退探索（32 回、c₁ = 1e−4）。目的値と勾配は `EvaluateCvt2D`（L170）が同じ評価で返す。テスト Root/Tests/GeometrySamplingTests.cpp:122、計測 GeometrySamplingBenchmarks.cpp:59 |
| Geometry/Advanced/AdvancedGeometry.cpp:255 `SolveTransport2D` | 半離散最適輸送の重み。疎な面積微分行列を CSR に組み、Jacobi 前処理 PCG（許容値 1e−10）で Newton 方向を求め、最大面積残差が減るまで刻みを半分にする（L304〜365）。目的値（Kantorovich 汎関数）は計算していない |
| Geometry/Processing/SurfaceProcessing.cpp:642 `DeformArap` | local-global ARAP。global 段は一様グラフ Laplacian を Jacobi 前処理 PCG で解く（L625〜639） |

IK（`IKSolver`、`TwoBone`、`InverseKinematics` 等の語）と FEM の全体組立（`FiniteElement`、`NeoHook`、`Constitutive` 等の語）は、検索した語の範囲では製品コードに見つからなかった。Animation の `TwoBone` は Animation/Tests/SkeletalDeformationSelfTests.cpp:165 のスキニング混合テスト名である。Math/Tensor/TangentOperator.h と TensorAutoDiff.h は単一要素の接線作用・エネルギー微分で、利用はテスト（Root/Tests/MathTensor*）に限られる。

## 2. 層と依存

- 新規の動的次元最適化は Raven::math、Math/Numerical/Optimization に置く。依存は Math と標準ライブラリのみ。Math は Physics・Geometry に依存しない（既存方針）。
- Application の評価関数の接続は利用側（Geometry）またはテストに置き、Geometry → Math の既存依存方向を守る。
- 既存の固定次元 API、`IterativeStatus`、`OptimizeCvt2D`・`SolveTransport2D`・`DeformArap` の挙動は変更しない。既存呼出箇所の置換は別途承認とする。

## 3. 方針（詳細は Baseline）

Master の Foundation（L93）に従い、動的次元の参照問題と計測を先に行い（LO01）、次に動的次元の L-BFGS（LO02）と line search 型 Newton-CG（LO03）を追加する。Newton-CG では負曲率、正則化、truncated CG、globalization を Baseline §4 で定義する。疎 Jacobian は LO01 の計測対象に含め、解法の追加は需要が出てから判断する。

## 4. Application 候補

Master L94 は IK、Geometry Processing、FEM の参照問題から 1 件を選ぶとする。§1 の検索結果では、製品コードに存在するのは Geometry Processing 側の 3 件だけである。

| 候補 | 確認した事実 | 評価 |
|---|---|---|
| CVT（`OptimizeCvt2D` / `EvaluateCvt2D`） | 目的値と勾配を返す公開関数があり、動的次元の自前 L-BFGS が Math の固定次元制約を理由に重複実装されている（Sampling.cpp:286） | **LO00 の提案**。同じ `EvaluateCvt2D` を Math の動的次元 L-BFGS / Newton-CG に渡し、既存 `OptimizeCvt2D` の LBFGS と目的値・勾配ノルム・評価回数を比較できる |
| 半離散最適輸送（`SolveTransport2D`） | 疎 Hessian（面積微分）と Newton+PCG があるが、目的値を計算しておらず刻み判定は残差 | 目的値の追加が必要なため初期対象外 |
| ARAP（`DeformArap`） | local-global 法。global 段は線形 | Newton 型最適化の需要が確認できないため初期対象外 |
| IK、FEM | 製品コードに該当なし（§1） | 対象の実装がないため初期対象外 |

CVT を採用するかは本書の PR レビューでユーザーが確定する。2026-12-16 にユーザーが LO00（PR 536）について「問題なさそうです。続きの対応お願いします」と回答し、LO01 の着手を承認した。

## 5. 実装順序

| ID | 成果物 | 完了条件 |
|---|---|---|
| LO00 | 既存資産、依存、契約、Application、検証計画 | 本書と Baseline の承認 |
| LO01 | 解法を追加しない計測（拡張 Rosenbrock、3D Poisson 二次エネルギー、CVT） | 既存固定次元 L-BFGS/BFGS/Newton と `OptimizeCvt2D` の反復・評価回数・時間・保持容量、前進 AD HVP と勾配差分 HVP の評価回数・誤差の記録 |
| LO02 | Math の動的次元 L-BFGS と workspace、動的次元の強 Wolfe 直線探索 | 固定次元 `LBFGS` と同一問題で一致、二次関数の既知解、拡張 Rosenbrock、失敗注入、反復上限、float、warm 割当 0 回 |
| LO03 | Math の line search 型 Newton-CG（truncated CG、負曲率処理、HVP callable） | 二次関数で 1 Newton 反復、非凸での負曲率検出、強制項、HVP 失敗注入、固定次元 `NewtonMinimize` との比較、warm 割当 0 回 |
| LO04 | 承認済み Application（CVT）と回帰・計測・文書 | `OptimizeCvt2D` LBFGS との目的値・勾配ノルム比較、既存 Geometry 回帰の非変更、MSVC x64 Debug/Release、include 解析、未検証範囲 |

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。LO01〜LO04 は実施済み（記録は §9〜§12）。§7 の完了条件（LO00〜LO04 と Application 1 件）を満たし、Phase 3 を完了とした（§12）。

## 6. Advanced Candidates

Master L95 の matrix-free HVP（逆モード上の HVP）、trust region（Steihaug-CG）、変数・制約 scaling、疎 KKT/QP、augmented Lagrangian、SQP、ADMM/proximal、対称不定値 KKT への MINRES は、LO01 以降の計測と需要を根拠に別途承認する。大規模 Gauss–Newton（LSQR/LSMR 内部反復）、`SolveTransport2D` の目的値追加と置換、box 制約付き L-BFGS-B も初期対象外。

2026-12-16 の確認（master `50659a8`）: trust region、augmented Lagrangian、SQP、ADMM、proximal、QP のコードは Root/Root/Raven にない（名前の grep）。拘束付き最適化は Math の固定次元 dense KKT（Constraint.h:37、:43）だけで、Math の外からの呼出は見つからなかった（§1 L36 と grep）。逆モード AD の `Tape`・`Variable` は `std::floating_point` の型だけを受け付ける（Tape.h:35、:59）。このためユーザーの承認（2026-12-16）により、Advanced Candidates は無拘束系の計測 LA00 から始める（§13）。拘束系（疎 KKT/QP、AL、SQP、ADMM/proximal、MINRES）は呼出元が見つかるまで対象外とする。

| マイルストーン | 内容 | 状態 |
|---|---|---|
| LA00 | 解法を追加しない計測（HVP の費用、Newton-CG の Hessian 作用の作り方、変数 scaling、非凸問題の負曲率・後退回数） | 実施（§13） |
| LA01 | Math の trust region 型 Newton-CG（Steihaug-CG） | 実施（§14） |
| LA02 | Math の前処理付き trust region 型 Newton-CG（前処理付き Steihaug-CG、M ノルムの信頼領域） | 実施（§15） |
| LA03 | 変数 scaling（前処理付き L-BFGS・line search 型 Newton-CG、固定対角の `DiagonalScaling`） | 実施（§16） |
| LA04 | CVT での比較（テストと計測のみ） | 実施（§17） |
| LA05 以降 | 別途承認する | 未承認 |

## 7. Verification / Completion Criteria

Master の CS-S06 と Phase 3 の Verification（L96）に従う。独立参照は小規模 N の既存固定次元ソルバーと既知解・有限差分。目的値、勾配ノルム、評価回数（関数・勾配・HVP）、ピークメモリ（workspace 保持容量と割当回数）を記録する。閾値は事前に固定し、失敗を隠すために緩めない。固定 seed、compiler、構成、コマンドを記録する。LO00〜LO04 の承認済み範囲と Application 1 件が検証されれば Phase 3 完了とする。Advanced Candidates の全実装は不要。拘束付き（KKT 残差、制約違反、rank deficiency）の検証は Advanced Candidates で拘束系を追加する時に適用する。

## 8. LO00 Record

2026-12-16 ユーザーが LO00（文書のみ）の着手を承認。LO01 は別途開始承認を要する。文書のみで、ビルド・テストは対象外。API のコンパイル適合性、収束性、性能は未検証。

## 9. LO01 Record（計測のみ、解法の追加なし）

2026-12-16 ユーザーが着手を承認。基準 SHA は LO00 の head（`b224102`、master `4a39057` + LO00 文書）。製品コードは変更していない。

### 追加したもの

- Root/Tests/LargeScaleOptimizationBenchmarks.cpp: Baseline §6 の 4 種の計測。既知解・参照との一致、評価回数の決定性、HVP の評価回数、CVT のエネルギー単調減少を `Check` で判定する（NDEBUG でも有効）。`--quick` は Poisson を 8³、CVT を r = 0.2 のみにした確認用。
- ビルドは test-windows-math.ps1 の `$samplingSources` と同じ Geometry の .cpp 13 個（Core/GeometryResult、Core/PolygonList、Topology 4 個、Math/Precision/RobustPredicate、Delaunay/TriangleConnectivity2D、Voronoi 4 個、Sampling/Sampling）を一緒にリンクする。
- vcxproj・structure.txt・Windows 用スクリプトは変更していない（MSVC 実行は LO04 で行う計画、Baseline §7）。

### 検証結果

| 構成 | コマンド | 結果 |
|---|---|---|
| g++ 13.3.0 `-std=c++23 -O2 -DNDEBUG -Wall -Wextra` | 全計測 | all checks passed。警告は `-Wmismatched-new-delete` 2 件（operator new 置換の `std::free`）。同じ置換を持つ既存 AdvancedCandidatesSpectralBenchmarks.cpp でも同じ警告が 4 件出ることを確認した |
| clang 18.1.3 `-std=c++23 -O2 -DNDEBUG -Wall -Wextra` | 全計測 | all checks passed、警告なし |
| g++ 13.3.0 `-O0 -g -fsanitize=address,undefined` | `--quick` | all checks passed、ASan/UBSan の報告なし |
| MSVC x64 Debug/Release | — | 未実行 |

### 計測値（Linux、Xeon 2.10GHz 4 コア、g++ 13.3.0 `-O2 -DNDEBUG`。時間は 5 回中央値の参考値）

拡張 Rosenbrock（初期値 (−1.2, 1) の繰返し、許容値 ‖∇f‖₂ ≤ 1e−8、解析勾配・解析 Hessian）:

| N | 解法 | 反復 | f 評価 | ∇f 評価 | Hessian 評価 | 時間 ms | 割当 | max\|x − 1\| |
|---|---|---|---|---|---|---|---|---|
| 2 | LBFGS<8> | 33 | 61 | 61 | 0 | 0.0099 | 0 | 2.54e−9 |
| 2 | BFGS | 33 | 65 | 65 | 0 | 0.0049 | 0 | 4.24e−10 |
| 2 | NewtonMinimize | 21 | 29 | 22 | 21 | 0.0031 | 0 | 1.21e−10 |
| 8 | LBFGS<8> | 33 | 61 | 61 | 0 | 0.0428 | 0 | 2.54e−9 |
| 8 | BFGS | 34 | 66 | 66 | 0 | 0.0338 | 0 | 1.17e−11 |
| 8 | NewtonMinimize | 21 | 29 | 22 | 21 | 0.0266 | 0 | 1.21e−10 |
| 32 | LBFGS<8> | 33 | 61 | 61 | 0 | 0.1594 | 0 | 2.54e−9 |
| 32 | BFGS | 34 | 66 | 66 | 0 | 0.3538 | 0 | 6.81e−13 |
| 32 | NewtonMinimize | 21 | 29 | 22 | 21 | 0.3613 | 0 | 1.21e−10 |

HVP（拡張 Rosenbrock、固定 seed 4242 の点と方向、解析 Hessian·v に対する相対誤差 max|·| / max|Hv|）:

| N | AutoHessianVectorProduct（f の HyperDual 評価 / 誤差 / 時間 ms） | AutoHessian·v（評価 / 誤差） | 勾配の前進差分（∇f 2 回、刻み h / 誤差） |
|---|---|---|---|
| 8 | 8 / 1.67e−16 / 0.00038 | 36 / 3.33e−16 | 3.502e−8 / 3.95e−8 |
| 32 | 32 / 1.72e−16 / 0.00530 | 528 / 1.72e−16 | 3.768e−8 / 3.68e−8 |

3D Poisson 二次エネルギー（7 点、Dirichlet、x* は固定 seed 777、許容値 1e−10）:

| n | 解法 | 反復 | 演算子適用 | 時間 ms | 割当 | 真残差 | max\|x − x*\| |
|---|---|---|---|---|---|---|---|
| 4,096 | CG | 71 | 73 | 15.175 | 4 | 9.07e−11 | 8.11e−10 |
| 4,096 | PCG（Jacobi） | 71 | 73 | 15.263 | 4 | 9.07e−11 | 8.11e−10 |
| 32,768 | CG | 127 | 129 | 203.689 | 4 | 8.52e−11 | 2.58e−9 |
| 32,768 | PCG（Jacobi） | 127 | 129 | 190.199 | 4 | 8.52e−11 | 2.58e−9 |

CVT（単位正方形、密度 1 + x、Poisson disk seed 24、‖∇E‖₂ ≤ 1e−6、反復上限 300。|grad| は終了後に `EvaluateCvt2D` を 1 回呼んで求めた値）:

| r | site 数（変数 n） | 方法 | 反復 | エネルギー 初期 → 終了 | \|grad\| | 時間 ms | 割当 | 停止 |
|---|---|---|---|---|---|---|---|---|
| 0.2 | 21（42） | Lloyd | 243 | 0.0150434901 → 0.0118319590 | 1.00e−6 | 13.570 | 132,271 | Converged |
| 0.2 | 21（42） | LBFGS | 75 | 0.0150434901 → 0.0118432609 | 7.61e−7 | 3.241 | 47,248 | Converged |
| 0.1 | 70（140） | Lloyd | 300 | 0.0042034226 → 0.0034971212 | 4.54e−6 | 40.266 | 531,168 | IterationLimit |
| 0.1 | 70（140） | LBFGS | 54 | 0.0042034226 → 0.0034952173 | 9.33e−7 | 8.380 | 100,706 | Converged |

clang 18.1.3 では、反復数・評価回数・誤差・割当は BFGS N = 2（34 反復、f/∇f 66 回、誤差 6.01e−12）を除いて g++ と同じだった。

### 計測から読める事実と未検証・残課題

- 拡張 Rosenbrock は 2 変数の独立な組の和で、初期値も全組同じため、LBFGS<8> と NewtonMinimize の反復数・評価回数は N = 2, 8, 32 で変わらなかった。次元に対する反復数の伸びを見る問題としては使えない。LO02 で動的次元の解法を測るときは、結合のある問題（例: 3D Poisson 二次エネルギー）を併用する。
- 既存の固定次元解法は計測区間で割当 0 回だった（`DenseVector` は `std::array`）。
- 前進モードの `AutoHessianVectorProduct` は f の評価が N 回で、N に比例する。勾配の前進差分は ∇f 2 回（∇f(x) を再利用すれば 1 回）で、誤差は 4e−8 程度だった。
- 3D Poisson は対角が定数 6 のため、Jacobi 前処理は一様なスケーリングとなり、CG と PCG の反復数は同じだった。既存 CG/PCG は求解ごとに割当 4 回を行う。終了時のエネルギー差は ±1e−10 程度（負値はエネルギー計算の丸め誤差の範囲）だった。
- CVT r = 0.2 では、Lloyd と LBFGS は異なる停留点に収束した（終了エネルギーが異なる）。r = 0.1 の Lloyd は反復上限 300 に達した。
- `OptimizeCvt2D` は `EvaluateCvt2D` の呼出回数を返さないため、CVT の評価回数は記録できていない。LO04 で `EvaluateCvt2D` を包んで数える。
- MSVC x64 Debug/Release は未実行（LO04 で実行する計画）。時間はコンテナの参考値。

## 10. LO02 Record（動的次元 L-BFGS）

2026-12-16 ユーザーが着手を承認（PR 537 のマージと同時）。基準は master `f02b19c`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Math/Numerical/Optimization/LargeScaleOptimization.h | `DynamicObjective` concept（`GetSize`、`Evaluate(x, value, gradient) -> bool`）、`LargeScaleOptimizationStatus`（Converged / IterationLimit / InvalidInput / EvaluationFailure / NonFinite / LineSearchFailed）、`LargeScaleOptimizationOptions`（勾配 2 ノルムの絶対許容値、既定 √ε、反復上限 1000）、`LargeScaleOptimizationResult` |
| Math/Numerical/Optimization/DynamicLbfgs.h/.inl | `LbfgsOptions`（履歴数、既定 8）、`LbfgsWorkspace`（`Reserve`、`GetStorageBytes`）、`MinimizeLBFGS`。直線探索は既存 `WolfeLineSearch` を span 版に移した強 Wolfe（同じ判定式・定数・二分法 zoom）で、受理されるのは常に直前の試行点なので最新の試行点と勾配だけを保持する |
| Root/Tests/LargeScaleOptimizationLbfgsTests.cpp | Baseline §8 の検証（下表） |
| Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt | 新規ヘッダー 3 個の登録 |
| LO00 Baseline §4 | 曲率条件を実装に合わせて更新（下記） |

既存の固定次元 API、`IterativeStatus`、`OptimizeCvt2D` は変更していない。

Baseline §4 からの変更: 曲率条件（履歴に加えない組）は当初「sᵀy ≤ 最小正規化数（`OptimizeCvt2D` と同じ）」としていたが、§8 の「固定次元 `LBFGS<History>` と反復列が一致」を満たすため、既存の固定次元 `LBFGS` と同じ「sᵀy ≤ ε·‖s‖₂·‖y‖₂」にした。内積・ノルム・更新は既存と同じ fma・スケーリングで計算する。

### 検証結果

| 構成 | 結果 |
|---|---|
| g++ 13.3.0 `-std=c++23 -O2 -DNDEBUG -Wall -Wextra -Wshadow` | all checks passed。警告は `-Wmismatched-new-delete` 1 件（テストの operator new 置換。LO01 §9 と同じ） |
| g++ 13.3.0 `-O0 -g`（NDEBUG なし） | all checks passed |
| g++ 13.3.0 `-O0 -g -fsanitize=address,undefined` | all checks passed、ASan/UBSan の報告なし |
| clang 18.1.3 `-std=c++23 -O2 -DNDEBUG -Wall -Wextra -Wshadow` | all checks passed、警告なし |
| 新規ヘッダー単独の `-fsyntax-only`（g++ / clang） | LargeScaleOptimization.h、DynamicLbfgs.h とも成功 |
| MSVC x64 Debug/Release | 未実行（LO04 で実行する計画） |

事前に固定した閾値と結果（g++ `-O2`）:

| 検証 | 閾値 | 結果 |
|---|---|---|
| 固定次元 `LBFGS<History>` との一致（拡張 Rosenbrock N = 2, 8, 32 × 履歴 8, 3、結合のある強凸問題 N = 8, 32 × 履歴 8, 1） | 反復数・評価回数が一致、解と目的値の差 ≤ 1e−12 | 全 10 件で反復数・評価回数が一致し、g++ では差 0（ビット一致）。clang では Rosenbrock N = 2 だけ差 7.55e−15（履歴 8）/ 2.22e−16（履歴 3）、他は 0 |
| 対角二次関数 n = 1000（dᵢ ∈ [1, 100]、許容値 1e−10） | ‖x − c‖∞ ≤ 1e−10 | 135 反復、152 評価、誤差 1.14e−11 |
| 拡張 Rosenbrock n = 1000（許容値 1e−8） | max\|x − 1\| ≤ 1e−6 | 34 反復、62 評価、誤差 1.93e−12 |
| 3D Poisson 二次エネルギー n = 4096（許容値 1e−5） | ‖x − x*‖₂ ≤ ‖∇f‖₂ / λmin（λmin = 3(2 − 2cos(π/17)) ≈ 0.1022） | Converged、64 反復、71 評価、‖∇f‖ 8.51e−6、誤差 4.48e−5 ≤ 8.32e−5（参考: 既存 CG は相対残差 1e−10 まで 71 反復） |
| float 対角二次関数 n = 100（許容値 1e−4） | 誤差 ≤ 1e−4 | 36 反復、誤差 1.37e−5 |
| 零勾配の初期値 | Converged、0 反復、1 評価 | 一致 |
| InvalidInput（寸法不一致、空、履歴 0、履歴の積のあふれ、負・NaN の許容値、NaN の初期値） | Evaluate を呼ばず、解を変更しない | 一致 |
| 評価失敗・非有限の注入（初期点の失敗 / 初期点の NaN / 30 回目の失敗 / 直線探索中の NaN） | EvaluationFailure / NonFinite / 最後に受理した点を保持 / 刻みを縮めて継続し収束 | 一致 |
| 反復上限 3 | IterationLimit、3 反復 | 一致 |
| 直線探索の失敗（下に有界でない Σxᵢ） | LineSearchFailed、固定次元版と同じ評価回数 | 一致 |
| workspace（n = 200、履歴 8） | warm 割当 0 回、決定性、保持容量 ≥ (2mn + 2m + 4n)·8 B、大きな n で使った workspace を小さな n に再利用して新規と同じ結果・割当 0 回 | cold 8 回 / warm 0 回、保持 32,128 B、一致 |

### 確認した事実と未検証・残課題

- 3D Poisson（n = 4096）で許容値を 1e−8 にすると、`MinimizeLBFGS` は ‖∇f‖ = 3.58e−6 の点で LineSearchFailed になった（72 反復、141 評価）。f* = −4053.70 で |f*|·ε = 9.0e−13 であり、強 Wolfe の十分減少条件は f の値の比較で判定するため、この規模の減少量を判定できない。既存の固定次元 `LBFGS` は同じ判定式を使う。結合のある強凸問題 N = 32 でも、許容値 1e−10 では固定次元版・動的次元版とも ‖∇f‖ ≈ 1.1e−9 で LineSearchFailed になり、反復列は一致した。許容値は問題の |f| に対して設定する必要がある。
- 評価失敗（`Evaluate` が false）は直ちに EvaluationFailure で終了する。直線探索中の非有限値は既存と同じく「減少しなかった」として刻みを縮める。
- MSVC x64 Debug/Release は未実行。LO01 の計測ファイルには LO02 の行をまだ加えていない（CVT への適用は LO04）。

## 11. LO03 Record（line search 型 Newton-CG）

2026-12-16 ユーザーが着手を承認。基準は master `8e4b72e`（PR 538 マージ後）。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Math/Numerical/Optimization/NewtonCG.h/.inl | `NewtonCgOptions`（強制項の上限 `m_MaxForcing`、既定 0.5、[0, 1)）、`NewtonCgWorkspace`（7·n 要素）、`MinimizeNewtonCG`（Nocedal & Wright, Algorithm 7.1） |
| Math/Numerical/Optimization/LargeScaleOptimization.h | `DynamicHessianProduct` concept（`Apply(x, direction, product) -> bool`）を追加。結果型に `m_NegativeCurvatureSteps` を追加（追加のみ、L-BFGS では 0） |
| Math/Numerical/Optimization/LargeScaleOptimization.inl（新規） | LO02 で DynamicLbfgs.inl に置いた内積・ノルム・有限判定の補助関数を移動（L-BFGS と Newton-CG で共有するため。処理は同一） |
| Root/Tests/LargeScaleOptimizationNewtonCgTests.cpp | Baseline §8 の検証（下表） |
| Raven.Foundation.Items.props、Raven.Foundation.vcxproj.filters、structure.txt | 新規ヘッダー 3 個の登録 |
| LO00 Baseline §4 | 曲率の閾値（ε = 0）と強制項の上限の設定を実装に合わせて更新 |

アルゴリズム: 内側 CG は z = 0 から ∇²f·p = −∇f を解き、‖r‖₂ ≤ ηₖ‖∇f‖₂（ηₖ = min(m_MaxForcing, √‖∇f‖₂)）で打ち切る（反復上限 n）。dᵀ∇²f·d ≤ 0 を検出した場合、1 反復目なら −∇f、それ以降は直前の z を方向とする。Hessian の修正は行わない。globalization は既存 `ArmijoLineSearch` と同じ定数（c₁ = 1e−4、縮小 0.5、初期刻み 1、評価上限 60）の Armijo 後退探索。既存の固定次元 API は変更していない。

### 検証結果

| 構成 | 結果 |
|---|---|
| g++ 13.3.0 `-std=c++23 -O2 -DNDEBUG -Wall -Wextra -Wshadow` | all checks passed。警告は `-Wmismatched-new-delete` のみ（テストの operator new 置換。LO01 §9 と同じ） |
| g++ 13.3.0 `-O0 -g`（NDEBUG なし） | all checks passed |
| g++ 13.3.0 `-O0 -g -fsanitize=address,undefined` | all checks passed、ASan/UBSan の報告なし |
| clang 18.1.3 `-std=c++23 -O2 -DNDEBUG -Wall -Wextra -Wshadow` | all checks passed、警告なし。出力は g++ と全行同じ |
| LO02 の L-BFGS テスト（補助関数の移動後、g++ / clang `-O2`） | all checks passed |
| 新規・変更ヘッダー単独の `-fsyntax-only`（g++ / clang） | LargeScaleOptimization.h、DynamicLbfgs.h、NewtonCG.h とも成功 |
| MSVC x64 Debug/Release | 未実行（LO04 で実行する計画） |

事前に固定した閾値と結果（g++ `-O2`）:

| 検証 | 閾値 | 結果 |
|---|---|---|
| 強凸二次関数 n = 1000（固有値 3 種、強制項上限 1e−12） | 外側 1 反復、‖x − c‖∞ ≤ 1e−10 | 1 反復、Hessian 作用 3 回、誤差 2.59e−14 |
| 拡張 Rosenbrock n = 1000（許容値 1e−8） | max\|x − 1\| ≤ 1e−6 | 強制項上限 0.5: 65 反復、93 評価、Hessian 作用 112 回、負曲率 34 回、誤差 1.11e−16。上限 1e−6: 22 反復、30 評価、作用 44 回、負曲率 0 回、誤差 0 |
| 固定次元 `NewtonMinimize` との比較（結合のある強凸問題 N = 8, 32、許容値 1e−10） | 両者 Converged、解の差 ≤ 2e−10 | N = 8: 差 3.66e−15（固定 7 反復 / Newton-CG 9 反復）。N = 32: 差 9.59e−12（7 / 10 反復） |
| Hessian 作用に `AutoHessianVectorProduct`（前進モード AD、N = 8）を使用 | Converged、max\|x − 1\| ≤ 1e−6 | 解析 Hessian と同じ 64 反復・作用 111 回、解の差 0 |
| 3D Poisson n = 4096（許容値 1e−5） | ‖x − x*‖₂ ≤ ‖∇f‖₂ / 0.1022、強制項上限 1e−12 で外側 1 反復かつ既定より少ない外側反復 | 上限 0.5: 12 反復、作用 71 回。上限 1e−12: 1 反復、作用 81 回、‖∇f‖ 2.10e−10。参考: 既存 CG は相対残差 1e−10 まで 71 反復 |
| 非凸 f = ½x₀² − ½x₁² + ¼x₁⁴ | 最小点 (0, ±1) に \|x₀\| ≤ 1e−10、\|\|x₁\| − 1\| ≤ 1e−10、\|f + ¼\| ≤ 1e−14 で到達、負曲率 ≥ 1 回 | 初期 (0, 0.5): 5 反復、負曲率 1 回（内側 1 反復目、−∇f を使用）。初期 (1, 1e−3): 15 反復、負曲率 9 回 |
| 内側 2 反復目の負曲率（初期 (1, 1e−3)、強制項上限 1e−12、外側 1 反復） | 作用 2 回、負曲率 1 回、解が 1 反復目の z（x₀ = 1 − α）と 1e−15 以内で一致 | 一致（x = (−2.000e−6, 2.000001e−3)） |
| 鞍点 (0, 0) から開始 | 0 反復で Converged（1 次の停留条件） | 一致 |
| float 二次関数 n = 100（許容値 1e−4） | 誤差 ≤ 1e−4 | 6 反復、誤差 0 |
| InvalidInput（寸法不一致、空、負の許容値、強制項上限 1・負・NaN、NaN の初期値） | Evaluate・Apply を呼ばず解を変更しない | 一致 |
| Hessian 作用の失敗・NaN の注入（5 回目） | EvaluationFailure / NonFinite、最後に受理した点を保持 | 一致 |
| 直線探索の失敗（2 回目以降の評価が NaN） | LineSearchFailed、評価 61 回、解を変更しない | 一致 |
| 反復上限 2 | IterationLimit、2 反復 | 一致 |
| workspace（n = 200） | warm 割当 0 回、決定性、保持容量 ≥ 7n·8 B、小さな n への再利用で新規と同じ結果・割当 0 回 | cold 7 回 / warm 0 回、保持 11,200 B、一致 |

### 確認した事実と未検証・残課題

- 拡張 Rosenbrock（n = 1000）では、強制項上限 0.5 で負曲率による打ち切りが 34 回起きた。上限 1e−6 では 0 回で、外側反復は 65 → 22、Hessian 作用は 112 → 44 だった。
- 3D Poisson では、内側 CG をほぼ厳密に解くと外側 1 反復（作用 81 回）、既定の強制項では外側 12 反復（作用 71 回）だった。
- 鞍点では勾配が 0 なので Converged になる（Hessian の固有値は調べない）。2 次の停留条件の確認は対象外。
- trust region（Steihaug-CG）、前処理付き内側 CG は Advanced Candidates のまま。MSVC x64 Debug/Release は未実行（LO04）。

## 12. LO04 Record（Application: CVT、回帰・計測・MSVC）

2026-12-16 ユーザーが着手を承認。基準は master `c2255f6`（PR 539 マージ後）、検証した head は `81e00ff`。

### 追加したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/LargeScaleOptimizationCvtTests.cpp | `EvaluateCvt2D` を `DynamicObjective` に包み（変数は site 座標の 2n 次元。領域外・重複の点は目的値 +∞、その他の失敗は false）、`MinimizeLBFGS` と `MinimizeNewtonCG`（Hessian 作用は勾配の前進差分、h = √ε(1 + ‖x‖∞)/‖v‖∞、x + hv が評価できない場合は後退差分）で最小化し、既存 `OptimizeCvt2D`（LBFGS）と比較する |
| scripts/test-windows-large-scale-optimization.ps1 | LO02〜LO04 のテストと LO01 の計測（Debug は `--quick`）を MSVC x64 でビルド・実行する |
| scripts/audit-large-scale-optimization-includes.py | Phase 3 で Math に追加した 6 ファイルの include（標準ライブラリと Raven/Math のみ）、Math → Physics の include がないこと、props・filters・structure.txt の登録、.inl の include、ヘッダー単独コンパイル（`--cxx`）を確認する |

`OptimizeCvt2D`・`EvaluateCvt2D` と Math の製品コードは変更していない。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O2 -DNDEBUG -Wall -Wextra -Wshadow`（CVT テスト） | all checks passed。テストファイル由来の警告なし |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra -Wshadow`（CVT テスト） | all checks passed。出力は時間を除き g++ と全行同じ |
| Linux g++ ASan/UBSan `-O0`（CVT テスト） | all checks passed、報告なし |
| Linux g++ `-O2`（既存 GeometrySamplingTests） | passed |
| include 監査（`--cxx g++` / `--cxx clang++`、`-Wall -Wextra -Wpedantic -Werror -fsyntax-only`） | passed。Math 275 ファイル、新規 6 ファイル、ヘッダー単独 3/3。既存 audit-advanced-numerical-includes.py も passed |
| MSVC 19.51.36260 x64 Debug（test-windows-large-scale-optimization.ps1、i9-10900K、fresh clone） | 終了コード 0、build.log に error / warning なし、LO02・LO03・LO04 all checks passed、LO01 `--quick` all checks passed |
| MSVC 19.51.36260 x64 Release（同上） | 終了コード 0、error / warning なし、LO02・LO03・LO04 all checks passed、LO01 all checks passed |

### CVT の結果（MSVC x64 Release、i9-10900K。時間は 1 回の計測の参考値。許容値 ‖∇E‖₂ ≤ 1e−6、反復上限 300、密度 1 + x、Poisson disk seed 24）

| r（変数 n） | 方法 | 反復 | `EvaluateCvt2D` 回数 | Hessian 作用 | 終了エネルギー | ‖∇E‖ | 時間 ms | 既存との差 |
|---|---|---|---|---|---|---|---|---|
| 0.2（42） | 既存 `OptimizeCvt2D` LBFGS | 75 | 記録不可 | — | 0.0118432609 | 7.61e−7 | 4.942 | — |
| 0.2（42） | `MinimizeLBFGS` m = 8 | 70 | 99 | — | 0.0118432609 | 3.31e−7 | 5.529 | −1.50e−11 |
| 0.2（42） | `MinimizeNewtonCG` | 18 | 137（目的 31 + 差分 106） | 106（負曲率 12 回） | 0.0118432609 | 5.45e−9 | 7.261 | −1.79e−11 |
| 0.1（140） | 既存 `OptimizeCvt2D` LBFGS | 54 | 記録不可 | — | 0.0034952173 | 9.33e−7 | 11.945 | — |
| 0.1（140） | `MinimizeLBFGS` m = 8 | 63 | 70 | — | 0.0034952172 | 8.81e−7 | 14.728 | −3.86e−11 |
| 0.1（140） | `MinimizeNewtonCG` | 12 | 120（目的 28 + 差分 92） | 92（負曲率 9 回） | 0.0034863323 | 6.94e−7 | 23.558 | −8.89e−6 |

判定（事前に固定）: 各解法が Converged、報告した勾配ノルムが許容値以下で再評価と一致（相対 1e−12）、終了エネルギーが初期値より小さい、`MinimizeLBFGS` の `Evaluate` 回数が結果の評価回数と一致。包み方の確認として、`EvaluateCvt2D` との値・勾配の一致、領域外・重複の +∞、勾配差分の Hessian 作用と中心差分（刻み 1e−5）の相対差 ≤ 1e−4（結果 7.25e−8）を確認した。

### MSVC と Linux で値が異なった行（判定はすべて合格）

| 項目 | Linux g++ 13.3.0 | MSVC 19.51 x64 Release |
|---|---|---|
| LO02 結合のある強凸問題 N = 32、許容値 1e−10（固定次元版と動的次元版の比較） | 両者 LineSearchFailed、17 反復、81 評価、‖∇f‖ 1.12e−9 | 両者 LineSearchFailed、18 反復、84 評価、‖∇f‖ 6.52e−10。両者の解は差 0 |
| LO03 結合のある強凸問題 N = 8（`NewtonMinimize` との比較） | Newton-CG 9 反復、作用 19 回、差 3.66e−15 | Newton-CG 10 反復、作用 25 回、差 1.67e−16 |
| LO04 CVT r = 0.1 Newton-CG の終了勾配ノルム | 4.64e−7 | 6.94e−7（反復・評価回数・エネルギーは同じ） |

差の原因は調べていない。

### 計測から読める事実と未検証・残課題

- r = 0.2 では 3 方法とも同じエネルギー（差 ≤ 1.8e−11）に収束した。r = 0.1 では `MinimizeLBFGS` は既存と同じエネルギー（差 −3.9e−11）、`MinimizeNewtonCG` は既存より 8.9e−6 低い別の停留点に収束した。
- Newton-CG の外側反復は既存 LBFGS より少ない（r = 0.1 で 12 対 54）が、勾配差分による Hessian 作用のため `EvaluateCvt2D` の回数は多く、この 1 回の計測では時間も長かった（23.6 ms 対 11.9 ms）。後退差分は使われなかった。
- 既存 `OptimizeCvt2D` は `EvaluateCvt2D` の回数を返さないため、評価回数の直接比較はしていない。
- `OptimizeCvt2D` の置換、固定 site（`m_Fixed`）の扱い、`SolveTransport2D`・ARAP への適用は対象外（Roadmap §2・§6）。
- MSVC の時間は 1 回の計測で、反復の中央値は取っていない。GPU・他 compiler（MSVC 以外の Windows 構成）は未実行。

### Phase 3 完了

§7 の完了条件（LO00〜LO04 の承認済み範囲と Application 1 件の検証）を満たしたため、Phase 3 を完了とする。Advanced Candidates（§6）の実装は要求しない。

## 13. LA00 Record（Advanced Candidates の計測、解法の追加なし）

2026-12-16 ユーザーが着手を承認（無拘束系の計測のみ）。基準は master `50659a8`（PR 540 マージ後）、検証した head は `25392ca`。

### 追加したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/LargeScaleOptimizationAdvancedBenchmarks.cpp | A. 拡張 Rosenbrock（N = 32、128、512）で f、解析勾配、逆モード勾配（`ReverseGradient`）、解析 H·v、勾配の前進差分 H·v、前進 AD の H·v（`AutoHessianVectorProduct`）の 1 回あたり時間と誤差。B. `MinimizeNewtonCG` を解析・勾配差分・前進 AD の 3 通りの Hessian 作用で解いた反復・評価・作用回数と時間。C. 対角二次関数（条件数 κ = 1〜1e6）と偶数番目の変数を σ 倍した拡張 Rosenbrock で `MinimizeLBFGS` / `MinimizeNewtonCG` の反復・評価回数。D. 連鎖 Rosenbrock、二重井戸の連鎖（μ = 0.1、原点近傍の初期点）、拡張 Rosenbrock で、Newton-CG（強制項上限 0.5 と 1e−6）の負曲率・後退回数と L-BFGS の結果。`--quick` は C・D を n = 100 にし、A の N = 512 と B の n = 128 を省く |
| scripts/test-windows-large-scale-optimization.ps1 | 上記をビルド・実行する手順を追加（Debug は `--quick`、出力は advanced-benchmarks.log） |

Math の製品コードは変更していない。判定（`Check`）は、AD・差分の H·v と解析値の一致（相対 1e−12 / 1e−5）、逆モード勾配と解析勾配の一致（相対 1e−12）、解析 Hessian 作用と勾配の中心差分の一致（相対 1e−6）、B の 3 通りの収束（max|x − 1| ≤ 1e−6）と前進 AD の反復数が解析と同じこと、C の基準構成（κ = 1、σ = 1）の収束、D の全実行の `Converged`、評価回数の決定性。C の他の構成は記録のみで判定しない。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O2 -DNDEBUG -Wall -Wextra` | all checks passed、警告なし |
| Linux clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra` | all checks passed、警告なし。時間を除き g++ と全行同じ |
| Linux g++ ASan/UBSan `-O0`（`--quick`） | all checks passed、報告なし |
| MSVC 19.51.36260 x64 Debug（ps1、i9-10900K、fresh clone） | 終了コード 0、error / warning なし、LO02〜LO04 と LO01 `--quick`、LA00 `--quick` all checks passed |
| MSVC 19.51.36260 x64 Release（同上） | 終了コード 0、error / warning なし、全計測 all checks passed |

反復・評価・作用回数、終了状態、目的値は MSVC Release・g++・clang で全行同じだった。

### A. HVP の費用（MSVC x64 Release、i9-10900K。ns/回、括弧内は解析勾配に対する比。中央値 5 回）

| N | f | 解析勾配 | 逆モード勾配 | 解析 H·v | 差分 H·v | 前進 AD H·v |
|---|---|---|---|---|---|---|
| 32 | 20.9（1.29） | 16.2（1.00） | 2069.1（128.04） | 26.2（1.62） | 72.5（4.49） | 3065.5（189.70） |
| 128 | 64.8（1.00） | 64.8（1.00） | 8305.5（128.10） | 90.1（1.39） | 330.8（5.10） | 45995.6（709.42） |
| 512 | 245.0（1.02） | 240.0（1.00） | 33210.0（138.38） | 350.0（1.46） | 1365.0（5.69） | 724540.0（3018.92） |

解析値に対する相対誤差: 前進 AD 1.1e−16〜3.5e−16（compiler・N による）、差分 2.8e−8〜3.7e−8。前進 AD の H·v は f の HyperDual 評価を N 回行う（Check で確認）。g++・clang の比も同じ桁だった（g++ 逆モード 122〜139、前進 AD 221〜3556）。clang では入力が不変のまま繰り返すと計算がループ外へ出ることを確認したため、各回で入力を設定し直している。

### B. Newton-CG の Hessian 作用の作り方（拡張 Rosenbrock、許容値 1e−8、MSVC x64 Release）

| n | 作り方 | 反復 | 評価 | 作用 | 作用のための追加評価 | 負曲率 | 時間 ms |
|---|---|---|---|---|---|---|---|
| 32 | 解析 | 65 | 93 | 112 | 0 | 34 | 0.034 |
| 32 | 勾配差分 | 67 | 94 | 115 | 勾配 115 | 36 | 0.044 |
| 32 | 前進 AD | 65 | 93 | 112 | f（HyperDual）3584 | 34 | 0.406 |
| 128 | 解析 | 65 | 93 | 112 | 0 | 34 | 0.128 |
| 128 | 勾配差分 | 67 | 94 | 115 | 勾配 115 | 36 | 0.171 |
| 128 | 前進 AD | 65 | 93 | 112 | f（HyperDual）14336 | 34 | 5.283 |

前進 AD と解析の解は max|差| = 0 で一致した。

### C. 変数 scaling（n = 1000、許容値は初期勾配ノルムの 1e−8 倍、MSVC x64 Release）

| 問題 | L-BFGS 反復 / 評価 / 状態 | Newton-CG 反復 / 評価 / 作用 / 負曲率 / 状態 |
|---|---|---|
| 二次 κ = 1 | 1 / 2 / Converged | 1 / 2 / 1 / 0 / Converged |
| 二次 κ = 1e2 | 89 / 98 / Converged | 15 / 16 / 118 / 0 / Converged |
| 二次 κ = 1e4 | 717 / 749 / Converged | 20 / 21 / 803 / 0 / Converged |
| 二次 κ = 1e6 | 5203 / 5354 / Converged（誤差 1.79e−3） | 24 / 25 / 5242 / 0 / Converged（誤差 7.35e−4） |
| Rosenbrock σ = 1e−2 | 45 / 68 / Converged | 20000 / 20001 / 37217 / 17217 / **IterationLimit**（誤差 1.98） |
| Rosenbrock σ = 1 | 33 / 61 / Converged | 64 / 92 / 110 / 34 / Converged |
| Rosenbrock σ = 1e2 | 34 / 75 / Converged | 27 / 56 / 40 / 0 / Converged |

誤差は既知解との相対誤差の最大値。κ = 1e6 の誤差は許容値（初期勾配ノルムの 1e−8 倍）の範囲での値。

### D. 非凸（n = 1000、許容値 ‖∇f‖ ≤ 1e−6、MSVC x64 Release）

| 問題 | 方法 | 反復 | 評価 | 作用 | 負曲率 | 後退 | 終了 f |
|---|---|---|---|---|---|---|---|
| 連鎖 Rosenbrock | Newton-CG 強制項 ≤ 0.5 | 2404 | 6057 | 17155 | 289 | 3652 | 1.3e−20 |
| 連鎖 Rosenbrock | Newton-CG 強制項 ≤ 1e−6 | 1487 | 1700 | 40343 | 11 | 212 | 3.9866（x = 1 でない停留点） |
| 連鎖 Rosenbrock | L-BFGS | 5014 | 5867 | — | — | — | 3.9e−16 |
| 二重井戸の連鎖 | Newton-CG 強制項 ≤ 0.5 | 28 | 44 | 46 | 18 | 15 | −217.024 |
| 二重井戸の連鎖 | Newton-CG 強制項 ≤ 1e−6 | 22 | 39 | 83 | 17 | 16 | −217.024 |
| 二重井戸の連鎖 | L-BFGS | 32 | 72 | — | — | — | −188.050 |
| 拡張 Rosenbrock | Newton-CG 強制項 ≤ 0.5 | 64 | 92 | 110 | 34 | 27 | 2.0e−14 |
| 拡張 Rosenbrock | Newton-CG 強制項 ≤ 1e−6 | 21 | 29 | 42 | 0 | 7 | 1.9e−18 |
| 拡張 Rosenbrock | L-BFGS | 33 | 61 | — | — | — | 8.1e−16 |

後退は Newton-CG の直線探索で刻みを縮めた回数（評価 − 1 − 反復）。二重井戸の連鎖の全体最小値は −n/4 = −250 で、どの方法も到達していない（判定対象外）。

### 計測から読める事実と未検証・残課題

- 前進 AD の H·v の費用は解析勾配の 190 倍（N = 32）から 3019 倍（N = 512）まで N とともに増えた。勾配差分の H·v は 4.5〜5.7 倍、逆モード勾配は 128〜138 倍だった。Newton-CG の反復数は解析と前進 AD で同じで、勾配差分では 2 反復多かった。
- 現在の `Tape` は `std::floating_point` 型だけを受け付けるため、逆モード上の HVP は AD 側の変更なしには計測できない。この計測では未実施。
- 偶数番目の変数を σ = 1e−2 倍した拡張 Rosenbrock では、Newton-CG が 20000 反復で IterationLimit になり、そのうち 17217 反復で負曲率による打ち切りが起きた。同じ問題で L-BFGS は 45 反復で収束した。σ = 1e2 では Newton-CG の反復は σ = 1 より少なかった。
- 二次関数では κ を 1e2 → 1e6 にすると、L-BFGS の反復は 89 → 5203、Newton-CG の Hessian 作用は 118 → 5242 に増えた。
- 連鎖 Rosenbrock では、Newton-CG（強制項 ≤ 0.5）は 6057 回評価し、そのうち後退が 3652 回だった。強制項 ≤ 1e−6 では x = 1 と異なる停留点（f = 3.9866）で止まった。
- LA01 の候補（提案。別途承認が必要）: 負曲率の打ち切りが多かった σ = 1e−2・連鎖 Rosenbrock・二重井戸を同じ条件で比べる trust region（Steihaug-CG）。trust region でこれらの反復・評価回数が減るかは未検証。
- 拡張 Rosenbrock 以外の HVP 費用、CVT など Application 上の scaling・非凸の挙動、時間の繰り返し誤差（5 回の中央値のみ）は未計測。拘束系の候補は呼出元がないため計測していない。

## 14. LA01 Record（trust region 型 Newton-CG）

2026-12-16 ユーザーが着手を承認。基準は master `e992abd`（PR 541 マージ後）、検証した head は `fd20d3e`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Math/Numerical/Optimization/TrustRegionNewtonCG.h/.inl（新規） | `TrustRegionOptions`（Δ₀ = 1、Δ̂ = 1e10、η = 1e−4、強制項上限 0.5）、`TrustRegionWorkspace`（7n）、`MinimizeTrustRegionNewtonCG`。内側は Steihaug-CG（Nocedal & Wright, Algorithm 7.2）、外側は Algorithm 4.1（ρ < ¼ で Δ ← ¼‖p‖、ρ > ¾ かつ境界上で Δ ← min(2Δ, Δ̂)、ρ > η で受理）。予測減少は内側 CG の量から更新し、Hessian 作用を追加しない。半径が ε·max(1, ‖x‖) を下回ったら `LineSearchFailed` |
| Math/Numerical/Optimization/LargeScaleOptimization.h | コメントのみ（`LineSearchFailed`・Hessian 作用回数・負曲率回数の trust region 型での意味）。型・値は変更なし |
| Root/Tests/LargeScaleOptimizationTrustRegionTests.cpp（新規） | 二次関数 1 反復、境界上の刻み（‖p‖ = Δ₀）、負曲率の境界刻み（手計算解）、棄却と半径縮小（目的値 +∞ の試行を含む）、拡張 Rosenbrock n = 1000、float、引数違反 7 種、評価・作用の失敗注入、半径の下限による終了、warm 割当 0 回 |
| Root/Tests/LargeScaleOptimizationAdvancedBenchmarks.cpp | LA00 の C・D に trust region の行を追加（判定は決定性のみ） |
| scripts/test-windows-large-scale-optimization.ps1、scripts/audit-large-scale-optimization-includes.py、props、filters、structure.txt | 新規テストと新規ヘッダーの登録 |

テストの閾値のうち 2 つは初回実行後に変更した。二次関数の Hessian 作用回数 = 異なる対角値の数（5）は、丸めで CG の残差が 0 にならず 60 回になったため、LO03 と同じ構成（異なる値 3、強制項上限 1e−12）にして作用回数を判定から外した。鞍点問題の許容値 1e−12 は、f の丸め（|f*|ε ≈ 5.6e−17）で減少を判定できず半径の下限で `LineSearchFailed` になったため、LO03 と同じ 1e−10 にした。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O2 -DNDEBUG -Wall -Wextra -Wshadow` | LA01 テスト・LA00 計測とも all checks passed。テストの警告は operator new 置換由来の `-Wmismatched-new-delete` のみ（LO01〜LO03 と同じ） |
| Linux clang 18.1.3 同上 | all checks passed。出力は時間を除き g++ と全行同じ |
| Linux g++ ASan/UBSan `-O0` | LA01 テスト、LA00 `--quick` とも all checks passed、報告なし |
| include 監査（`--cxx g++` / `--cxx clang++`） | passed。Math 277 ファイル、新規 8 ファイル、ヘッダー単独 4/4 |
| MSVC 19.51.36260 x64 Debug / Release（ps1、i9-10900K、fresh clone） | 終了コード 0、error / warning なし。LO02・LO03・LA01・LO04 テストと LO01・LA00 計測が all checks passed。反復・評価・作用回数は Linux と同じ |

### LA00 の問題での比較（n = 1000、MSVC x64 Release。Newton-CG は §13 と同じ値）

| 問題 | line search 型 Newton-CG 反復 / 評価 / 作用 / 負曲率 / 状態 | trust region 型 反復 / 評価 / 作用 / 負曲率 / 状態 |
|---|---|---|
| Rosenbrock σ = 1e−2 | 20000 / 20001 / 37217 / 17217 / IterationLimit | 61 / 65 / 89 / 10 / Converged（誤差 1.67e−6） |
| Rosenbrock σ = 1 | 64 / 92 / 110 / 34 / Converged | 46 / 52 / 65 / 2 / Converged |
| Rosenbrock σ = 1e2 | 27 / 56 / 40 / 0 / Converged | 53 / 55 / 60 / 0 / Converged |
| 二次 κ = 1 | 1 / 2 / 1 / 0 | 6 / 7 / 6 / 0（Δ₀ = 1 で初期点から解まで距離 31.6） |
| 二次 κ = 1e6 | 24 / 25 / 5242 / 0 | 25 / 26 / 4963 / 0 |
| 連鎖 Rosenbrock 強制項 ≤ 0.5 | 2404 / 6057 / 17155 / 289、f = 1.3e−20 | 3918 / 4904 / 23070 / 11、棄却 985、f = 1.2e−15 |
| 連鎖 Rosenbrock 強制項 ≤ 1e−6 | 1487 / 1700 / 40343 / 11、f = 3.9866 | 3392 / 3997 / 22672 / 25、棄却 604、f = 7.7e−16 |
| 二重井戸の連鎖 強制項 ≤ 0.5 | 28 / 44 / 46 / 18、f = −217.024 | 22 / 27 / 35 / 7、棄却 4、f = −204.779 |
| 拡張 Rosenbrock 強制項 ≤ 0.5 | 64 / 92 / 110 / 34 | 47 / 53 / 66 / 2、棄却 5 |

### 計測から読める事実と未検証・残課題

- σ = 1e−2 の拡張 Rosenbrock は、trust region 型では 61 反復で収束した（line search 型は 20000 反復で IterationLimit）。
- σ = 1e2、二次関数（κ = 1〜1e4）では trust region 型の反復は line search 型と同じか多かった。二次 κ = 1 で 6 反復なのは Δ₀ = 1 から半径を 2 倍ずつ広げたためで、Δ₀ は利用側のスケールに依存する。
- 連鎖 Rosenbrock では、trust region 型は評価回数が少なく（4904 対 6057）、Hessian 作用が多かった（23070 対 17155）。強制項 ≤ 1e−6 では line search 型と違い f ≈ 0 の点に着いた。
- 二重井戸の連鎖では、trust region 型は line search 型と別の局所最小点（f = −204.779）に着いた。どちらも全体最小値 −250 には着いていない。
- 変数 scaling（前処理・対角スケーリング）、前処理付き Steihaug-CG、CVT など Application での比較は未実施。棄却時に内側 CG を最初から解き直しており、前回の CG を再利用する最適化はしていない。

## 15. LA02 Record（前処理付き trust region 型 Newton-CG）

2026-12-17 ユーザーが LA02〜LA04 の分割と LA02 の着手を承認（LA03・LA04 は開始前に別途承認）。基準は master `436f915`（PR 542 マージ後）、検証した head は `be654c7`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.h/.inl（新規） | `PreconditionedTrustRegionWorkspace`（8n）、`MinimizePreconditionedTrustRegionNewtonCG`。設定は LA01 の `TrustRegionOptions` をそのまま使う。内側は前処理付き CG（Gould, Lucidi, Roma, Toint, SIAM J. Optim. 9(2), 1999, Algorithm 4.1）、信頼領域は M ノルムで、‖z‖²_M・zᵀMd・‖d‖²_M を同論文 (5.11)〜(5.13) の漸化式で更新する（M の作用を追加しない）。打ち切りは LA01 と同じく前処理前の残差の 2 ノルム。前処理の失敗・rᵀM⁻¹r ≤ 0 は `EvaluationFailure`、非有限は `NonFinite`。半径の下限は LA01 と同じ式で、加えて棄却した試行点が丸めで現在点と全成分で等しい場合も `LineSearchFailed` |
| Math/Numerical/Optimization/LargeScaleOptimization.h | `DynamicPreconditioner` concept（`Apply(x, residual, output)`、output = M⁻¹·residual）を追加。終了状態のコメントに前処理付き版の意味を追記（型・値は変更なし） |
| Root/Tests/LargeScaleOptimizationPreconditionedTrustRegionTests.cpp（新規） | 恒等の前処理と LA01 の比較（5 問題）、M = ∇²f で 1 反復、境界の刻みの M ノルム（1 反復目で越える場合と内側 CG が数反復してから越える場合、M を直接使って計算）、M = diag(1, 4) の負曲率の境界刻み（手計算解）、σ = 1e−2 Rosenbrock に M = S²、float、引数違反 7 種、評価・作用・前処理の失敗注入、半径の下限と刻みの消失による終了、warm 割当 0 回 |
| Root/Tests/LargeScaleOptimizationAdvancedBenchmarks.cpp | LA00 の C に固定対角前処理（二次関数は dᵢ、σ 倍 Rosenbrock は S²）、D に Jacobi 前処理（現在点の Hessian 対角の絶対値、下限 1e−6·max(1, max|hⱼⱼ|)）の PrecTR 行を追加（判定は決定性のみ） |
| scripts/test-windows-large-scale-optimization.ps1、scripts/audit-large-scale-optimization-includes.py、props、filters、structure.txt | 新規テストと新規ヘッダーの登録 |

LA01 の `MinimizeTrustRegionNewtonCG` と `TrustRegionWorkspace` は変更していない。テストの閾値は初回実行の前に固定し、変更していない。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O2 -DNDEBUG -Wall -Wextra -Wshadow` | LO02・LO03・LA01・LA02・LO04 テストと LO01・LA00 計測が all checks passed。LA02 テストと LA00 計測の警告なし（既存テストの警告は operator new 置換由来の `-Wmismatched-new-delete` のみ） |
| Linux clang 18.1.3 同上 | all checks passed、警告なし。LA02 テストの出力と LA00 の TrustCG・PrecTR 行は時間を除き g++ と同じ |
| Linux g++ ASan/UBSan `-O0` | LA02 テスト、LA00 `--quick` とも all checks passed、報告なし |
| include 監査（`--cxx g++` / `--cxx clang++`） | passed。ヘッダー単独 5/5 |
| MSVC 19.51.36260 x64 Debug / Release（ps1、i9-10900K、fresh clone） | 終了コード 0、error / warning なし。LO02・LO03・LA01・LA02・LO04 テストと LO01・LA00 計測が all checks passed |

### 恒等の前処理と LA01 の比較（MSVC Release・g++・clang で同じ）

| 問題 | 反復 / 評価 / 作用 / 負曲率（LA01 = LA02） | 解の最大絶対差 |
|---|---|---|
| 拡張 Rosenbrock n = 1000、強制項 ≤ 0.5 | 48 / 54 / 68 / 2 | 0 |
| 拡張 Rosenbrock n = 1000、強制項 ≤ 1e−6 | 25 / 28 / 52 / 0 | 0 |
| Rosenbrock σ = 1e−2 n = 1000 | 62 / 66 / 91 / 10 | 1.42e−14 |
| 鞍点 (0, 0.5) | 6 / 9 / 8 / 2 | 0 |
| 二次関数 n = 1000 | 11 / 12 / 24 / 0 | 0 |

### LA00 の問題での比較（n = 1000、MSVC x64 Release。TrustCG は §14 と同じ値）

| 問題 | 前処理 M | trust region 型（M = I）反復 / 評価 / 作用 / 負曲率 | 前処理付き 反復 / 評価 / 作用 / 負曲率 | 備考 |
|---|---|---|---|---|
| 二次 κ = 1e2 | dᵢ（= ∇²f） | 18 / 19 / 110 / 0 | 8 / 9 / 8 / 0 | |
| 二次 κ = 1e4 | dᵢ | 22 / 23 / 809 / 0 | 11 / 12 / 11 / 0 | |
| 二次 κ = 1e6 | dᵢ | 25 / 26 / 4963 / 0（誤差 1.48e−3） | 14 / 15 / 14 / 0（誤差 0） | |
| Rosenbrock σ = 1e−2 | S² | 61 / 65 / 89 / 10 | 34 / 38 / 53 / 4 | |
| Rosenbrock σ = 1 | S² = I | 46 / 52 / 65 / 2 | 46 / 52 / 65 / 2 | 同一 |
| Rosenbrock σ = 1e2 | S² | 53 / 55 / 60 / 0 | 37 / 41 / 55 / 0 | |
| 連鎖 Rosenbrock 強制項 ≤ 0.5 | Jacobi | 3918 / 4904 / 23070 / 11、f = 1.2e−15 | 1989 / 2011 / 7886 / 10、f = 3.986623854 | 前処理付きは x = 1 でない停留点 |
| 連鎖 Rosenbrock 強制項 ≤ 1e−6 | Jacobi | 3392 / 3997 / 22672 / 25、f = 7.7e−16 | 1813 / 2020 / 15226 / 1、f = 3.986623854 | 同上 |
| 二重井戸の連鎖 強制項 ≤ 0.5 | Jacobi | 22 / 27 / 35 / 7、f = −204.779 | 217 / 300 / 302 / 186、f = −208.828 | |
| 二重井戸の連鎖 強制項 ≤ 1e−6 | Jacobi | 18 / 22 / 66 / 10、f = −204.779 | 217 / 300 / 324 / 186、f = −208.828 | |
| 拡張 Rosenbrock 強制項 ≤ 0.5 | Jacobi | 47 / 53 / 66 / 2 | 43 / 47 / 63 / 5 | |
| 拡張 Rosenbrock 強制項 ≤ 1e−6 | Jacobi | 24 / 27 / 50 / 0 | 30 / 32 / 54 / 0 | |

### MSVC と Linux で値が異なった行（判定はすべて合格）

| 項目 | Linux g++ 13.3.0 / clang 18.1.3 | MSVC 19.51 x64 Release |
|---|---|---|
| 二重井戸の連鎖 PrecTR 強制項 ≤ 0.5 | 211 / 290 / 292 / 175、f = −208.8250937 | 217 / 300 / 302 / 186、f = −208.8282619 |
| 二重井戸の連鎖 PrecTR 強制項 ≤ 1e−6 | 210 / 289 / 310 / 175、f = −208.8250937 | 217 / 300 / 324 / 186、f = −208.8282619 |
| LA02 テスト σ = 1e−2 Rosenbrock M = S² | 35 / 39 / 55 / 4 | 35 / 39 / 55 / 4（同じ） |

差の原因は調べていない。

### 計測から読める事実と未検証・残課題

- 二次関数で M = ∇²f の場合、前処理付きの Hessian 作用は外側反復 1 回あたり 1 回だった（κ = 1e6 で 4963 → 14）。外側反復が 1 にならないのは Δ₀ = 1 から半径を 2 倍ずつ広げるため。
- σ = 1e−2 の拡張 Rosenbrock では、M = S² で反復が 61 → 34 に減った。σ = 1 では M = I のため LA01 と同じ値だった。
- 連鎖 Rosenbrock では、Jacobi 前処理付きは評価・作用回数が少なかったが、x = 1 と異なる停留点（f = 3.986623854、§13 の line search 型・強制項 ≤ 1e−6 と同じ値）で止まった。二重井戸の連鎖では反復が 22 → 217 に増え、到達した f は低かった（−208.828 対 −204.779。全体最小値 −250 には未到達）。
- Jacobi 前処理の下限 1e−6 は計測用に選んだ値で、他の値は試していない。前処理の呼出回数は結果に含めておらず、前処理の費用は時間にのみ含まれる。
- 半径の下限 ε·max(1, ‖x‖₂) は M ノルムの Δ と比べるため、M のスケールが 1 から大きく離れると意味が変わる（テストでは M = 1e40·I で「刻みの消失」による終了を確認）。
- 変数 scaling（LA03）と CVT での比較（LA04）は未実施で、それぞれ開始前に別途承認を要する（LA03 は §16 で実施）。

## 16. LA03 Record（変数 scaling: 前処理付き L-BFGS と line search 型 Newton-CG）

2026-12-17 ユーザーが着手を承認。基準は master `06c4d2d`（PR 543 マージ後）、検証した head は `0abaafb`。

### 追加・変更したもの

| ファイル | 内容 |
|---|---|
| Math/Numerical/Optimization/DiagonalScaling.h/.inl（新規） | 固定対角の前処理 `DiagonalScaling`（`FromDiagonal` は空・非正・非有限・逆数があふれる対角を拒否、`Apply` は寸法不一致で false）。`DynamicPreconditioner` を満たす |
| Math/Numerical/Optimization/DynamicLbfgs.h/.inl | `MinimizePreconditionedLBFGS` を追加。初期行列を γ·M⁻¹（初回 γ = 1、以降 γ = sᵀy / (yᵀM⁻¹y)、M は新しい点で評価）にする。既存の `MinimizeLBFGS` と実装を共有し、前処理なしは `if constexpr` で従来と同じ計算順。M⁻¹ の出力は既存 workspace の未使用配列に受け、容量は変えない |
| Math/Numerical/Optimization/NewtonCG.h/.inl | `MinimizePreconditionedNewtonCG` を追加。内側を前処理付き CG（打ち切りは前処理前の残差の 2 ノルム）、1 反復目の負曲率では p = −M⁻¹∇f。M⁻¹r は内側 CG の間だけ試行点用の配列に置き、容量は 7n のまま。前処理なしは従来と同じ計算順 |
| Math/Numerical/Optimization/LargeScaleOptimization.h | 内部用 `detail::NoPreconditioner` と、終了状態・concept のコメントを追記（型・値は変更なし） |
| Root/Tests/LargeScaleOptimizationScalingTests.cpp（新規） | 恒等の前処理と既存版の完全一致（L-BFGS 3 問題、Newton-CG 4 問題）、σ = 2⁻⁷ の Rosenbrock で M = S² の L-BFGS が変数変換に対して不変、M = ∇²f で 1 反復、M = diag(1, 4) の負曲率の代替方向（手計算解）、σ = 1e−2 Rosenbrock に M = S²、`DiagonalScaling` の検査、float、前処理の失敗注入（開始時の false・NaN・不定値、L-BFGS の γ 更新時、Newton-CG の内側途中）、引数違反、workspace 容量の不変と warm 割当 0 回 |
| Root/Tests/LargeScaleOptimizationAdvancedBenchmarks.cpp | LA00 の C・D に LA02 と同じ前処理を使う LBFGS-M・NewtonCG-M 行を追加（判定は決定性のみ） |
| scripts/test-windows-large-scale-optimization.ps1、scripts/audit-large-scale-optimization-includes.py、props、filters、structure.txt | 新規テストと新規ヘッダーの登録 |

テストの閾値は初回実行の前に固定し、変更していない。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 `-O2 -DNDEBUG -Wall -Wextra -Wshadow` | LO02・LO03・LA01・LA02・LA03・LO04 テストと LO01（`--quick`）・LA00 計測が all checks passed。警告は operator new 置換由来の `-Wmismatched-new-delete` のみ（LO01〜LA01 と同じ） |
| Linux clang 18.1.3 同上 | all checks passed、警告なし。LA03 テストの出力と LA00 の追加行は時間を除き g++ と同じ |
| Linux g++ ASan/UBSan `-O0` | LA03・LO02・LO03 テストと LA00 `--quick` が all checks passed、報告なし |
| 既存出力の回帰（g++） | LO02・LO03 テストの出力、LA00 計測の既存行（LBFGS・NewtonCG・TrustCG・PrecTR）は時間を除き LA02 時点と同じ |
| include 監査（`--cxx g++` / `--cxx clang++`） | passed。ヘッダー単独 6/6 |
| MSVC 19.51.36260 x64 Debug / Release（ps1、i9-10900K、fresh clone） | 終了コード 0、error / warning なし。全テストと LO01・LA00 計測が all checks passed |

### 確認した一致・不変性（MSVC Release・g++・clang で同じ）

- 恒等の前処理: L-BFGS（拡張 Rosenbrock、σ = 1e−2 Rosenbrock、二次関数）と Newton-CG（拡張 Rosenbrock 強制項 0.5・1e−6、二次関数、鞍点）で、回数・終了状態が既存と同じで、解の差は 0。
- σ = 2⁻⁷ の拡張 Rosenbrock に M = S²: 前処理付き L-BFGS は σ = 1 の `MinimizeLBFGS` と同じ 34 反復・62 評価で、max|S·y − x| = 0。

### LA00 の問題での比較（n = 1000、MSVC x64 Release。前処理なしの値は §13・§14・§15 と同じ）

| 問題 | 前処理 M | L-BFGS → L-BFGS-M 反復 / 評価 | Newton-CG → Newton-CG-M 反復 / 評価 / 作用 / 負曲率 |
|---|---|---|---|
| 二次 κ = 1e2〜1e6 | dᵢ（= ∇²f） | 89〜5203 → 1 / 2 | 15〜24 → 1 / 2 / 1 / 0 |
| Rosenbrock σ = 1e−2 | S² | 45 / 68 → 33 / 61 | 20000（IterationLimit）→ 93 / 113 / 157 / 53 |
| Rosenbrock σ = 1 | I | 33 / 61 → 33 / 61 | 64 / 92 / 110 / 34 → 同じ |
| Rosenbrock σ = 1e2 | S² | 34 / 75 → 33 / 61 | 27 / 56 / 40 / 0 → 64 / 92 / 95 / 19 |
| 連鎖 Rosenbrock 強制項 ≤ 0.5 | Jacobi | 5014 / 5867 → 3487 / 4592（f = 1.2e−15） | 2404 / 6057、f = 1.3e−20 → 20000 / 20002、IterationLimit（f = 702.6） |
| 連鎖 Rosenbrock 強制項 ≤ 1e−6 | Jacobi | — | 1487 / 1700、f = 3.9866 → 1483 / 1678、f = 3.986623854 |
| 二重井戸の連鎖 | Jacobi | 32 / 72、f = −188.050 → 64 / 365、f = −190.339 | 28 / 44、f = −217.024 → 77 / 458、f = −220.073 |
| 拡張 Rosenbrock 強制項 ≤ 0.5 | Jacobi | 33 / 61 → 39 / 63 | 64 / 92 / 110 / 34 → 32 / 58 / 47 / 3 |
| 拡張 Rosenbrock 強制項 ≤ 1e−6 | Jacobi | — | 21 / 29 / 42 / 0 → 21 / 29 / 42 / 0 |

Rosenbrock σ = 1e−2・1e2 の L-BFGS-M（M = S²）は 33 / 61 で、σ = 1 の L-BFGS と同じ回数だった（σ が 2 のべき乗でないため丸めは一致しない。不変性の判定はテストの σ = 2⁻⁷ で行った）。

### MSVC と Linux で値が異なった行（判定はすべて合格）

| 項目 | Linux g++ 13.3.0 / clang 18.1.3 | MSVC 19.51 x64 Release |
|---|---|---|
| 二重井戸の連鎖 NewtonCG-M 強制項 ≤ 0.5 | 70 / 389 / 101 / 62、f = −220.0729859 | 77 / 458 / 111 / 69、f = −220.072988 |
| 二重井戸の連鎖 NewtonCG-M 強制項 ≤ 1e−6 | 70 / 389 / 119 / 66、f = −220.0729859 | 77 / 458 / 131 / 72、f = −220.072988 |
| 二重井戸の連鎖 L-BFGS-M | 68 / 403、f = −190.0212385 | 64 / 365、f = −190.3393584 |

LA02 の PrecTR 行と同じく、二重井戸の連鎖の Jacobi 前処理の行だけが compiler で異なった。差の原因は調べていない。

### 計測から読める事実と未検証・残課題

- 前処理なしの line search 型 Newton-CG が IterationLimit だった σ = 1e−2 の Rosenbrock は、M = S² で 93 反復で収束した。L-BFGS は 45 → 33 反復。
- 二次関数で M = ∇²f の場合、L-BFGS-M・Newton-CG-M とも 1 反復だった（初回方向 −M⁻¹∇f が Newton 方向になるため）。
- σ = 1e2 の Rosenbrock では、Newton-CG-M（M = S²）は前処理なしより反復が多かった（27 → 64）。line search 型 Newton-CG の内側の打ち切りが前処理前の残差の 2 ノルムで、変数変換に対して不変でないことが関係するかは調べていない。
- Jacobi 前処理（現在点の |Hessian 対角|、下限 1e−6·max(1, max|hⱼⱼ|)）の line search 型 Newton-CG は、連鎖 Rosenbrock（強制項 ≤ 0.5）で 20000 反復の IterationLimit になった（負曲率 19989 回）。Jacobi の下限の値は計測用の選択で、他の値は試していない。
- 現在点に依存する前処理（CVT のセル質量など）を `DynamicPreconditioner` として作る例と、CVT での比較は LA04（別途承認）で行う。

## 17. LA04 Record（CVT での比較）

2026-12-17 ユーザーが着手を承認。基準は master `d077274`（PR 544 マージ後）、検証した head は `d25d3a8`。製品コード（Math・Geometry）は変更していない。

### 追加したもの

| ファイル | 内容 |
|---|---|
| Root/Tests/LargeScaleOptimizationCvtComparisonTests.cpp（新規） | LO04 と同じ入力（r = 0.2・0.1、密度 1 + x、Poisson disk seed 24、許容値 ‖∇E‖₂ ≤ 1e−6、反復上限 300）と同じ包み方（`CvtObjective`・勾配差分の `CvtHessianProduct`。直前に評価した点のセル質量も保持するよう拡張）で、`OptimizeCvt2D`、L-BFGS・line search 型 Newton-CG・trust region 型 Newton-CG の前処理なし・前処理付きの 7 通りを比べる。前処理 `CvtMassPreconditioner` は site i の 2 座標に M = diag(2·mᵢ)（mᵢ はセル質量、下限 1e−12·max 2mⱼ）。質量は直前に評価した点なら再利用し、異なる点では `EvaluateCvt2D` を追加で呼ぶ |
| scripts/test-windows-large-scale-optimization.ps1 | 上記の登録（Geometry の .cpp と一緒にビルド） |

判定（事前に固定、LO04 と同じ）: 各解法が Converged、報告した勾配ノルムが許容値以下で再評価と一致（相対 1e−12）、終了エネルギーが初期値より小さい。前処理の確認として、−M⁻¹∇E が重心への移動 c − x と一致すること（最大絶対差 ≤ 1e−12、結果 5.2e−17）と、評価済みの点では `EvaluateCvt2D` を追加で呼ばないことを確認した。−M⁻¹∇E = c − x は、`EvaluateCvt2D` の勾配が −2·moment、重心が x + moment / mass であること（Sampling.cpp）から成り立つ。

### 検証結果

| 構成 | 結果 |
|---|---|
| Linux g++ 13.3.0 / clang 18.1.3 `-O2 -DNDEBUG -Wall -Wextra -Wshadow` | all checks passed、警告なし。出力は時間を除き g++ と clang で同じ |
| Linux g++ ASan/UBSan `-O0` | all checks passed、報告なし |
| MSVC 19.51.36260 x64 Debug / Release（ps1、i9-10900K、fresh clone） | 終了コード 0、error / warning なし。LO02・LO03・LA01〜LA04・LO04 テストと LO01・LA00 計測が all checks passed |

### CVT の結果（MSVC x64 Release、i9-10900K。時間は 1 回の計測の参考値）

`EvaluateCvt2D` 回数は目的関数の評価、勾配差分の Hessian 作用、前処理のための追加評価（括弧内）をすべて含む。エネルギー差は `OptimizeCvt2D` の終了エネルギーとの差。

| r（変数 n） | 方法 | 反復 | 評価 | Hessian 作用 / 負曲率 | `EvaluateCvt2D` 回数 | エネルギー差 | ‖∇E‖ | 時間 ms |
|---|---|---|---|---|---|---|---|---|
| 0.2（42） | 既存 `OptimizeCvt2D` LBFGS | 75 | 記録不可 | — | 記録不可 | 0 | 7.61e−7 | 4.921 |
| 0.2（42） | `MinimizeLBFGS` | 70 | 99 | — | 99 | −1.50e−11 | 3.31e−7 | 5.565 |
| 0.2（42） | 前処理付き L-BFGS | 52 | 62 | — | 62 | −1.130e−5 | 7.16e−7 | 3.478 |
| 0.2（42） | `MinimizeNewtonCG` | 18 | 31 | 106 / 12 | 137 | −1.79e−11 | 5.45e−9 | 7.259 |
| 0.2（42） | 前処理付き Newton-CG | 18 | 41 | 90 / 15 | 131 | −1.69e−11 | 2.13e−7 | 6.356 |
| 0.2（42） | trust region 型 | 19 | 25 | 76 / 6 | 110 | −1.130e−5 | 6.09e−7 | 5.896 |
| 0.2（42） | 前処理付き trust region 型 | 17 | 24 | 93 / 7 | 141（12） | +1.342e−5 | 1.30e−8 | 7.571 |
| 0.1（140） | 既存 `OptimizeCvt2D` LBFGS | 54 | 記録不可 | — | 記録不可 | 0 | 9.33e−7 | 12.003 |
| 0.1（140） | `MinimizeLBFGS` | 63 | 70 | — | 70 | −3.86e−11 | 8.81e−7 | 14.711 |
| 0.1（140） | 前処理付き L-BFGS | 79 | 94 | — | 94 | −3.403e−6 | 8.31e−7 | 19.735 |
| 0.1（140） | `MinimizeNewtonCG` | 12 | 28 | 92 / 9 | 120 | −8.885e−6 | 6.94e−7 | 23.674 |
| 0.1（140） | 前処理付き Newton-CG | 13 | 32 | 95 / 11 | 127 | +3.964e−6 | 7.00e−7 | 25.384 |
| 0.1（140） | trust region 型 | 24 | 32 | 151 / 7 | 198 | −2.894e−6 | 4.39e−8 | 39.704 |
| 0.1（140） | 前処理付き trust region 型 | 18 | 26 | 142 / 7 | 204（18） | +1.871e−6 | 1.87e−8 | 40.671 |

### MSVC と Linux で値が異なった行（判定はすべて合格）

| 項目 | Linux g++ 13.3.0 / clang 18.1.3 | MSVC 19.51 x64 Release |
|---|---|---|
| r = 0.1 `MinimizeNewtonCG` の終了勾配ノルム | 4.64e−7 | 6.94e−7（LO04 §12 と同じ差。回数・エネルギーは同じ） |
| r = 0.1 前処理付き Newton-CG | 13 / 35 / 92 / 11、‖∇E‖ 1.82e−7、エネルギー差 +3.963e−6 | 13 / 32 / 95 / 11、‖∇E‖ 7.00e−7、エネルギー差 +3.964e−6 |

差の原因は調べていない。

### 計測から読める事実と未検証・残課題

- 7 通りとも許容値まで収束したが、終了エネルギーは解法によって異なり、同じ初期点から別の停留点に着いた（r = 0.2 で 3 種類、r = 0.1 で 6 種類のエネルギー値）。前処理の有無で着く点が変わった組もある。どの停留点が局所最小点かは調べていない。
- r = 0.2 では前処理付き L-BFGS の反復・評価が最も少なかった（52 / 62、`MinimizeLBFGS` は 70 / 99）。r = 0.1 では逆に前処理付きのほうが多かった（79 / 94 対 63 / 70）。
- line search 型・trust region 型 Newton-CG では、前処理の有無で `EvaluateCvt2D` 回数の差は r = 0.2 で −6〜+31、r = 0.1 で +6〜+7 だった。前処理付き trust region 型は、棄却後の点で質量を求めるための追加評価が 12 回・18 回あった。
- 時間は前処理付き L-BFGS（r = 0.2）だけが既存 `OptimizeCvt2D` より短かった（3.478 ms 対 4.921 ms）。1 回の計測の参考値。
- 前処理付き trust region 型の Δ₀ は既定の 1（M ノルム）のまま比べた。CVT のスケールに合わせた Δ₀ は試していない。
- `OptimizeCvt2D` の置換や、Geometry 側で前処理付き解法を使う変更は行っていない（別途承認が必要）。
