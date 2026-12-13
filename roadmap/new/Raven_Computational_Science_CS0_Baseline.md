# Raven Computational Science — CS0 Baseline

調査日: 2026-12-13  
参照コミット: f2d864ed7e39149297c576ad96611a6d197599f5  
状態: 静的調査済み（重点範囲）、CS0 完了ゲート未達。今回のビルド・テスト再実行なし。

## 1. 根拠と判定

既存の Raven_Math_Roadmap.md、Raven_Math_Phase0_Baseline.md、Raven_Math_Geometry_Tensor_Roadmap.md、Raven_Computational_Geometry_Roadmap.md、docs/Physics/Roadmap/ImplementationProgress.md を優先する。本資料は横断索引であり、既存計画を置換しない。
実装確認はソース本文、API確認は宣言、テスト確認はテストソースまたは登録、過去成功は既存記録を指す。未確認は未実装を意味しない。参照コミットは検索結果と重点 Solver の固定取得に使用した。他の取得は既定ブランチであり、全ファイルの同一コミット固定は未確認。

## 2. CS03/04/06 — Solver 実装比較

基準パス: Root/Root/Raven/
- Math/Numerical/LinearAlgebra/MatrixFreeSolver.h, .inl, DenseIterativeSolver.h, SparseMatrix.h
- Physics/Numerical/Linear/LinearSolver.cpp, .inl, LinearSolveTypes.h, LinearOperatorConcept.h

| 項目 | Math MatrixFree | Physics Linear |
|---|---|---|
| 型 | floating_point T、実行時サイズ | double、実行時サイズ |
| Operator | GetSize, Apply | 左記 + GetDiagonal, IsSymmetricPositiveDefinite |
| 解法 | CG は恒等前処理 PCG を呼ぶ | Jacobi, CG, Jacobi PCG |
| 前処理 | 任意 callable、正の対角逆数 | 内蔵 Jacobi |
| SPD | 呼出側前提、rho/curvature 正値検査 | SPD 宣言を検査、rho/curvature 正値検査 |
| Workspace | solve ごとに4 vector | 呼出側 LinearWorkspace の5 buffer 再利用 |
| 残差 | 漸化式、収束候補と終了時に真残差、必要時再始動 | 各反復で真残差、候補検証後に解を公開 |
| 停止 | norm(r)/norm(b) <= tolerance、b=0 は絶対値 | norm(r) <= max(absTol, relTol*norm(b)) |
| 結果 | 相対残差（b=0 は絶対）、反復数 | 絶対 L2 残差、反復数 |
| 失敗 | InvalidInput, OperatorFailure, PreconditionerFailure, Breakdown | InvalidInput, RequiresPositiveDefinite, Breakdown |
| 空系 | 明示拒否なし | count=0 を拒否 |
| 実行 | serial inner_product、hypot、fma | serial/SIMD/Jobs の curvature dot、scaled norm |
| dispatch | template | virtual 互換入口から static dispatch、直接 static 入口 |

結論: CG/PCG の数学的重複は確認したが、数値契約・性能・失敗時の更新契約が異なる。既存 Math roadmap 拡張 Phase 3 は Physics 経路維持を明記。即時統合や移管はしない。Math に Jobs/RHI 依存を導入しない。

### 相互運用候補（提案）
NA1: GetSize/Apply の最小 concept を基準に非所有 adapter を検討。Physics 側への adapter は対角と SPD 宣言を別途供給する。長方形 CSR を CG に渡さない。
NA2: 共通テスト fixture を先行し、残差単位・ゼロ RHS・許容誤差・status の非可逆変換を明示する。
NA3: Math の再利用 workspace overload を追加検討。既存 API を維持し、cold/warm allocation を比較する。
NA4: 真残差の頻度を揃えた比較と現行契約の比較を分ける。Apply 回数、反復数、時間、割当、解誤差を計測。SPD/非SPD、非有限、alias、空系、ゼロ RHS、初期収束、上限、operator/preconditioner failure を含める。
NA5: Math の終了時真残差再測定が失敗 status を上書きし得る点、Physics の初期 InvalidInput 残差既定値0を確認する回帰を追加候補とする。静的指摘であり不具合再現済みではない。
NA6: 必要性と性能が確認された場合のみ純粋 reduction/反復核を抽出。格子、境界条件、GPU、Jobs、Multigrid は Physics に維持。

## 3. CS05 — テスト対応表

Math/Geometry テストは Root/Tests/、実行登録は scripts/test-windows-math.ps1。以下はテスト本文の関数名確認または既存ロードマップによる対応。個別 assertion の全網羅性は未監査。

| アルゴリズム・機能 | テストファイル・関数 | 根拠 |
|---|---|---|
| 行列演算 | MathStage4LinearAlgebraTests.cpp / TestBasicOperations | 本文 |
| LU/Cholesky/LDLT 等 | 同 / TestDirectSolvers | 本文、個別 assertion 要照合 |
| QR | 同 / TestQR | 本文 |
| 固有値 | 同 / TestEigen | 本文 |
| SVD | 同 / TestSVD | 本文 |
| dense 反復解法 | 同 / TestIterativeSolvers | 本文 |
| COO/CSR, CG/PCG | MathExpansionPhase3Tests.cpp / TestSparseSolve | 本文、収束・上限・初期収束 |
| block CSR, Hessian-vector product | 同 / TestBlockAndAD | 本文、AutoHessianVectorProduct |
| 非線形 Newton | MathStage6Tests.cpp / TestNewtonSystem | 本文 |
| 拘束・KKT・Lagrange | 同 / TestConstraints, TestKKT, TestLagrangeMultiplier | 本文 |
| 非線形最小二乗 | 同 / TestNonlinearLeastSquares | 本文 |
| line search・scalar minimization | 同 / TestLineSearch, TestScalarMinimization | 本文 |
| GD/Newton/BFGS/L-BFGS 系 | 同 / TestGradientOptimizers | 本文、個別 assertion 要照合 |
| projected gradient | 同 / TestProjectedGradient | 本文 |
| Gauss-Newton/LM | 同 / TestLeastSquaresOptimizers | 本文 |
| Nelder-Mead | 同 / TestNelderMead | 本文 |
| ODE | 同 / TestExplicitODE, TestStiffStability, TestImplicitODE, TestSymplecticEnergy, TestAdaptiveODE | 本文 |
| DDG | MathExpansionPhase4Tests.cpp / TestPlane, TestSphereAndInvalidMesh, TestCylinderDirections | 本文 |
| RNG・分布 | MathStage7Tests.cpp / TestRandomEngines, TestUniformDistributions, TestContinuousDistributions, TestDiscreteDistributions | 本文 |
| sampling/QMC/MC | 同 / TestGeometricSampling, TestLowDiscrepancy, TestPoissonDisk, TestStratifiedAndMonteCarlo | 本文 |
| 統計・回帰 | 同 / TestDescriptiveStatistics, TestRunningStatistics, TestRegression | 本文 |
| 基本信号 | 同 / TestSignal | 本文 |
| FFT/ND | MathExpansionPhase5Tests.cpp / TestFourier, TestNd | 本文 |
| Haar/DCT | MathExpansionPhase6Tests.cpp / TestTransforms | 本文・既存記録 |
| Tensor | MathTensorAlgebraTests, MathSecondOrderTensorTests, MathFourthOrderTensorTests, MathTensorIntegrationTests | script 登録 |
| HalfEdge/QuadEdge | GeometryTopologyTests | roadmap・script |
| Convex Hull | GeometryConvexHullTests | roadmap・script |
| Delaunay 2D | GeometryDelaunayTests | roadmap・script |
| Voronoi 2D | GeometryVoronoiTests | roadmap・script |
| Power/Regular | GeometryWeightedTests | roadmap・script |
| constrained meshing | GeometryMeshingTests | roadmap・script |
| Poisson/CVT | GeometrySamplingTests | roadmap・script |
| spatial structures | GeometrySpatialTests | roadmap・script |
| tetrahedral | GeometryTetrahedralTests | roadmap・script |
| Voronoi 3D | GeometryVoronoi3DTests | roadmap・script |
| volume meshing | GeometryVolumetricTests | roadmap・script |
| smoothing/QEM/remeshing/ARAP | GeometryProcessingTests | roadmap・script |
| implicit/SDF/Boolean/reconstruction | GeometryImplicitTests | roadmap・script |
| alpha/homology/transport | GeometryAdvancedTests | script、個別 assertion 未照合 |

Physics: Root/Root/Raven/Physics/Tests/PhysicsFieldSelfTests.cpp
| 対象 | 関数 | 実行入口 |
|---|---|---|
| Jacobi/CG/PCG | RunLinearSolverSelfTests → VerifyLinearIterations, VerifyStaticLinearMethod (3種) | --test-linear-solver |
| dense/sparse Poisson | 同 → VerifyPoisson, VerifySparsePoisson | 同 |
| 失敗契約 | 同 → VerifyStaticLinearFailure | 同 |
| geometric multigrid | RunMultigridSelfTests, VerifyMultigridKernels | --test-multigrid |
| SIMD/Jobs dot と PCG | RunCpuExecutionSelfTests | --test-cpu-execution |
| dispatch 性能 | RunLinearDispatchBenchmark | --benchmark-linear-dispatch |
| CPU 性能 | RunCpuExecutionBenchmark | --benchmark-cpu-execution |
| multigrid 性能 | RunMultigridBenchmark | CLI 名要確認 |
| grid/differential/AMR/MAC | RunNumericalGridSelfTests, RunGridDifferentialSelfTests, RunAdaptiveGridSelfTests, RunMacFluidSelfTests | 既存進捗参照 |

過去記録: Math 拡張 Phase3/5/6 は MSVC x64 Debug/Release 全体ビルド・数学テスト成功。Geometry Stage11/12 は MSVC Release Foundation と既存・追加テスト成功。今回の再実行ではない。
過去ベンチ: Math Phase3 の512行 SPD、128回積、5回中央値 Dense 32.103ms / CSR 0.344ms、格納 2097152B / 29688B。組立と入出力を除外。Physics dispatch は8³/32³、warmup後3回中央値、multigrid は8³/32³/64³、setup/solve/total を分離。異なる問題なので直接速度比較しない。

## 4. ロードマップ修正

既存として扱い新規実装リストから除く: CSR/block CSR、CG/PCG、Hessian-vector product (HyperDual、N回評価)、KKT/Lagrange の基礎、ARAP、Haar wavelet、STFT/Hann/Hamming、DCT、PCG32/Xoshiro/SplitMix64、Halton/Sobol/Hammersley、基本統計。KKT の大規模疎解法、一般 wavelet、汎用窓関数は別課題。Trust Region は既存 roadmap で需要発生時検討。

| 分野 | 次の候補（未確認は調査先行） |
|---|---|
| Graph | Job/Scene/Geometry/Physics の内部探索を調査、Graph View、DAG、連結性 |
| Numerical | Solver 相互運用、GMRES/MINRES/BiCGSTAB、ILU/IC、Lanczos/Arnoldi |
| Optimization | 動的次元、疎 AD、既存 HVP の大規模化、Newton-CG、疎 KKT/QP |
| DEC | 既存 topology と DDG の接続、cochain/Hodge star、幾何 PDE |
| Continuum | SoftBody/FEM/材料構成則を精査後、Tensor/Geometry/Solver を再利用 |
| Control | PID/状態空間/推定/最適制御の既存利用調査 |
| Stochastic | 確率過程、MCMC、SDE、統計推定 |
| Signal | FIR/IIR設計、resampling、Haar 以外の wavelet、streaming |

## 5. CS07 — 依存関係

確認済み直接 include: Math/DifferentialGeometry/TriangleMesh.h → SparseMatrix, MatrixFreeSolver。Geometry/Advanced/AdvancedGeometry.cpp, Geometry/Implicit/ImplicitGeometry.cpp, Geometry/Processing/SurfaceProcessing.cpp → Math SparseMatrix/MatrixFreeSolver。Physics/Fluid/MacFluidReference.h と Physics/Electromagnetism/GridElectromagnetism.cpp → Physics LinearSolver。Math Solver は Foundation.Items.props、Physics Solver は Runtime.Items.props に登録。
提案: Core ← Math/Graph core ← Geometry/Control/Physics numerical ← domain/application（矢印は依存先）。Graph spectral は Math に依存可。Graph adapter は利用側に置く。全 include グラフ・循環・禁止依存の自動解析は未実施。

## 6. 完了ゲート

| ID | 状態 | 残作業 |
|---|---|---|
| CS03 | 重点調査済み | 全アルゴリズム本文、Graph/Control/Continuum の詳細 |
| CS04 | Solver 比較済み、境界案 | adapter 契約承認 |
| CS05 | 重点テスト対応済み | 全 assertion 対応、固定コミット再実行、同一 fixture 比較 |
| CS06 | Solver 重複確認 | その他の重複候補の本文比較 |
| CS07 | 直接依存一部確認 | 全 include 解析 |
| CS08 | 修正候補あり | CS0 gate 後に Master 確定 |

CS0 を完了扱いにしない。次の実装タスクは同一 SPD fixture の cross-solver 回帰と workspace/Apply 回数計測。既存コード変更は本資料の範囲外。
