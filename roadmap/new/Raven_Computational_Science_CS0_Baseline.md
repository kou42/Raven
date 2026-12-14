# Raven Computational Science — CS0 Baseline

調査日: 2026-12-13  
参照コミット: f2d864ed7e39149297c576ad96611a6d197599f5  
状態: CSV07 の技術判定と Master Roadmap 案を追記。CS0 は完了承認待ちのため Partial。

## 1. 根拠と判定

既存の Raven_Math_Roadmap.md、Raven_Math_Phase0_Baseline.md、Raven_Math_Geometry_Tensor_Roadmap.md、Raven_Computational_Geometry_Roadmap.md、docs/Physics/Roadmap/ImplementationProgress.md を優先する。本資料は横断索引であり、既存計画を置換しない。
実装確認はソース本文、API確認は宣言、テスト確認はテストソースまたは登録、過去成功は既存記録を指す。未確認は未実装を意味しない。初回の参照コミットは検索結果と重点 Solver の固定取得に使用し、その他は既定ブランチから取得した。第6節の CSV06 調査と依存解析には、同節に記載した固定コミットを使用した。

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
NA5: 初回調査で挙げた Math の終了時真残差再測定による失敗 status の上書きと、Physics の初期 InvalidInput 残差既定値0は CSV02 で再現した。扱いは [Solver Results](Raven_Computational_Science_CS0_Solver_Results.md) の CSV02 を参照。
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
| multigrid 性能 | RunMultigridBenchmark | --benchmark-multigrid |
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
提案: Core ← Math/Graph core ← Geometry/Control/Physics numerical ← domain/application（矢印は依存先）。Graph spectral は Math に依存可。Graph adapter は利用側に置く。固定コミット全体の静的 include グラフ・循環・禁止依存の確認は CSV06 を参照。

## 6. CSV06 — 固定コミットの残存調査

固定基準 `f9361aeb6a76e501712525007796482f2214e4e6`（CSV05 マージ後の `master`）。以下のコードパスは `Root/Root/Raven`、単体テスト名は `Root/Tests` からの相対表記。**既存**は記載した適用範囲で本文を確認、**部分**はドメイン固有または試験用に限るもの、**未確認**は今回の対象の本文・登録・検索で確定できなかったものを指す。優先度は高が CSV07 の範囲確定に必要、候補が需要や実装計画の確定後に評価する項目。

### Graph

| 能力・現状 | ソースとテストの根拠 | 重複・残課題と依存先 |
|---|---|---|
| Jobs／DAG **部分** | `Core/Jobs/JobSystem.h::Submit` と `JobSystem.cpp::WorkerLoop` に FIFO と future。Debug 起動 `JobSystemSelfTests` は2 worker・戻り値42・16件完了を検査 | Core の実行器を再利用する。依存付きスケジューラ・トポロジカルソートは未確認。候補は Core/Jobs と Graph |
| 階層探索・循環拒否 **既存** | `Scene/SceneGraph.cpp::GetDescendants` が訪問済み集合を持つキューで探索。 `Gltf/NodeHierarchy.cpp::ValidateAcyclic` は再帰訪問状態で cycle を拒否。SceneGraph は親先行と再親子化時の循環拒否、glTF は3段の合成変換・循環・不正 TRS を検査 | Scene/runtime と glTF の階層に限定。任意の Graph View は高、同じ木探索の再実装は不要 |
| Animation 遷移 **既存** | `Animation/AnimatorStateMachine.cpp::EvaluateTransitions` は exit time・条件・優先度を評価し、遷移開始後だけ trigger を消費。 `BlendTreeRuntimeSelfTests` は条件遷移・パラメータ更新を検査 | 再生時の状態機械として維持。汎用 DAG への変換は候補外 |
| Union Find とメッシュ連結 **既存** | `Geometry/Topology/TopologyValidation.cpp::AnalyzeTopology` の内部 `DisjointSet` は face／corner／boundary に利用。 `GeometryTopologyTests` は球／トーラスの Euler 標数、別成分の割り当て、入力順不変性を検査 | Geometry 固有の実装を再利用候補とし、公開 API の需要を Graph と確認する。優先度は候補 |
| 最短路 **部分** | `Math/DifferentialGeometry/TriangleMeshAnalysis.inl::EdgeDistances` は距離の priority queue を使う。 `MathExpansionPhase4Tests::TestPlane` は格子上の距離3、非連結頂点の無限大を検査。 `HeatDistances` は別の幾何距離 | メッシュ用 Dijkstra 相当を重複実装しない。一般グラフの負重みや全点対は未確認。依存先は Math/Graph |
| Physics island **部分** | `Physics/Electromagnetism/GridElectromagnetism.cpp::SolveElectromagneticPotential` は電極からの到達可能セルをキューで探索。 `ElectromagnetismSelfTests` は分離島を含む入力の終了状態を検査。 `PhysicsWorld.cpp` と `Physics/Solver/ContactSolver` は接触制約処理を持つ | 電極到達性と剛体拘束 island は別の目的。汎用 island／カラー分割は未確認。Physics/Solver が候補 |
| RHI 依存管理 **部分** | `Renderer/RHI/RHICompute.h` の明示 Barrier と `Platform/DirectX12/DX12Compute.cpp::Transition` のリソース状態遷移を確認。 `ExplicitSceneFrameSelfTests` はフレームと診断イベント／描画統計の回帰 | 自動 Render Graph の DAG、パス並べ替え、リソース寿命解析は未確認。GPU バリアの実機確認は今回の範囲外。Graphics/Platform が候補 |
| SCC／coloring／partitioning **未確認** | 上記ドメインと追跡済み C/C++ の記号検索を確認。階層 cycle 検出と無向 Union Find には SCC の契約がない | CSV07 で Graph core 候補に分類。必要な入力表現・向き・連結性と実行規模を Graph と利用側で決める。高 |

### Control

| 能力・現状 | ソースとテストの根拠 | 重複・残課題と依存先 |
|---|---|---|
| カメラ **部分** | `Scene/SceneCameraSystem.cpp::ResolveRuntimeCameraEntity`・`UpdatePrimaryCamera` と `Editor/EditorCamera.cpp::Update`。入力差分から yaw／pitch と移動を更新する。Debug `EditorViewportGeometrySelfTests` は world ray の組み立てを検査 | カメラ選択・入力・投影を維持。閉ループ追尾や安定性の回帰は未確認。Scene/Editor が候補 |
| キャラクター速度と軌道予測 **既存（対象限定）** | `Character/CharacterController.cpp` は目標速度に向け `MoveTowards` で加減速を制限。 `Animation/CharacterTrajectoryPredictor.cpp::Predict` は現在速度と目標から予測位置・yaw を積分。 `CharacterCeilingCollisionSelfTests` と character animation 回帰は走行入力と速度段、接地条件を検査 | 既存運動契約を再利用する。汎用 trajectory tracking や推定器は未確認。Character/Animation が候補 |
| Joint／ragdoll・復帰 **部分** | `Physics/Ragdoll/RagdollConstraintSolver.cpp::SolvePositionConstraint`／`SolveAngularConstraint` に反復制約。 `CharacterRagdollRecoverySelfTests` は接地／空中の復帰、位置・yaw・継承速度を `--test-scene-transforms` で検査 | 制約と姿勢復帰を維持。関節モーターの目標応答・PID の契約や同一性は未確認。Physics/Character が候補 |
| Vehicle、PID、状態空間、推定 **未確認** | 上記の入力・予測・制約、vehicle／motor／PID／Kalman／state space の記号を照合した。 `PhysicsWorldControl.cpp` の速度・力・インパルス API は制御対象への入力 | Master で制御対象と観測値を先に選ぶ。既存の目標速度・状態機械の置換は候補外。Character/Physics が高 |

### Continuum

| 能力・現状 | ソースとテストの根拠 | 重複・残課題と依存先 |
|---|---|---|
| SoftBody と時間積分 **既存（XPBD）** | `Physics/SoftBody/SoftBodySolver.cpp` の位置予測・距離／曲げ拘束・補正後速度更新、`SoftBodyJelly.cpp::StepSoftBodyJelly` の四面体体積拘束。 `SoftBodyIntegratedStepSelfTests` は統合ステップと接触による速度変化を検査。 `SoftBodyVolumeConstraintSelfTests` の圧縮／反転回復は assertion を確認（個別実行なし） | XPBD を既存能力として維持する。四面体の形状と材料 FEM は別の契約。Physics/SoftBody が高 |
| strain／stress・構成則・接線・要素アセンブリ **部分** | `Math/Tensor/TensorNotation.h::ToVoigtStrain`、`TangentOperator.h::AssembleTangentTensor/Matrix`。 `MathTensorIntegrationTests::TestElementEnergy` のテスト専用 `NeoHookean` が単一四面体の力・接線を AD と連鎖律で比較し、並進不変性と HVP を検査 | Tensor と単一要素の参照検証を再利用する。製品材料モデル、全体アセンブリ、機械 FEM の時間積分は未確認。Tensor/Geometry/Physics Numerical が高 |
| Fluid／Thermal **既存（個別モデル）** | `Physics/Fluid/SPHSolver.cpp::ComputeDensity` と圧力／粘性、`MacFluidReference.cpp::ProjectMacVelocity` の圧力投影、`Physics/Thermal/ThermalMaterial.h` の材料設定。SPH テストは内部経路間の密度・圧力・力の一致、MAC は投影後発散、Thermal は格子回帰を検査 | 根拠のある既存流体・熱処理を再利用。機械の応力材料 interface をここから推定しない。Physics/Fluid・Thermal は候補 |
| MPM／fracture **未確認** | Physics／Geometry の対象ソースで記号と粒子／格子構造を確認した。調べた粒子または SDF 格子経路から材料点転送・亀裂進展を確認できない | Master で必要シーン・参照解・連続体モデルとの依存を先に決める。Physics/Continuum と Geometry が候補 |

### 数値計算関連の API・assertion 照合

| 候補・現状 | 既存 API と検証 | 残課題と依存先 |
|---|---|---|
| Numerical **既存／部分** | `Math/Numerical/LinearAlgebra` の dense 分解・CG と `SparseMatrix`／MatrixFree CG・PCG。 `MathStage4LinearAlgebraTests` は既知解、零 RHS、非 SPD、`MathExpansionPhase3Tests` は CSR と停止契約。 `Math/Numerical/ODE` は陰的 Euler／中点と Dormand–Prince を持ち、`MathStage6Tests` は剛性安定性・誤差次数と終了時刻を検査 | 既存分解・ODE・CG を新規枠から除く。GMRES／MINRES／BiCGSTAB、ILU／IC、Lanczos／Arnoldi は確認できた対象の外で、需要・非対称性・規模を Numerical と確定する。高 |
| Optimization **既存／部分** | `Math/Numerical/Optimization` の BFGS／L-BFGS／Gauss–Newton／LM、`Nonlinear/Constraint` の KKT、`Math/AutomaticDifferentiation` の HVP／reverse AD。 `MathStage6Tests` は Rosenbrock 解・KKT 残差・ランク落ち、`MathExpansionPhase3Tests` は HVP、`MathStage5Tests` は reverse AD と無効 tape を検査 | 動的疎次元、Newton-CG、疎 KKT／QP と規模別性能は未確認。Numerical/AD/Optimization が高 |
| DEC **部分** | `Geometry/Advanced/AdvancedGeometry.h::ComputeHomology` と `FilteredSimplex`、`Math/DifferentialGeometry/TriangleMeshAnalysis.inl` の cotangent と heat。 `GeometryAdvancedTests` は境界を2回適用した結果が空になること、球／充填複体の Betti 数を検査。 `MathExpansionPhase4Tests` は stiffness 対称性・定数零空間・lumped mass を検査 | 位相境界と DDG を再利用する。向き付き cochain・離散外微分・Hodge star の自由度と境界条件は未確認。Geometry/Topology と Math が高 |
| Stochastic **既存／部分** | `Math/Random`、`Math/Sampling`、`Math/Statistics`。 `MathStage7Tests` は RNG 参照列・Sobol 参照点・Poisson disk の最小距離・MC 誤差スケーリング、`MathExpansionPhase5Tests` は再現可能な層別サンプルを検査 | RNG、分布、QMC／MC、既存統計を再利用する。MCMC、確率過程・SDE の遷移則と精度回帰は未確認。Random/Statistics と Numerical が候補 |
| Signal **既存／部分** | `Math/Signal` の FFT/ND、STFT、基本フィルタ、Haar/DCT。 `MathExpansionPhase5Tests` は Parseval、逆変換、STFT サイズと stride 拒否、Phase 6 は Haar roundtrip／DCT-II 直接和、`MathStage7Tests` はフィルタ応答を検査 | 既存変換と基本フィルタを再利用する。汎用 FIR/IIR 設計、polyphase resampling、一般 wavelet／streaming の契約は未確認。Signal が候補 |

### 依存の観測と検証

- [依存解析レポート](Raven_Computational_Science_CS0_Include_Analysis.md)に、対象1,457ファイル、include 指示6,772件（条件付き96件）の集計を保存した。Math → Physics、Foundation → Runtime 専有ソースへの直接／推移到達と、Foundation → Runtime の ProjectReference は検出なし。ProjectReference 循環なし。
- ファイル循環は `Core/Containers/HandlePool.h` ↔ `WeakHandle.h` の1件。両方に `#pragma once` があり、`HandlePool.h` は型宣言後に `WeakHandle.h` を取り込む。Debug の `--test-memory-containers` は通過。独立ヘッダーの include 順を網羅したわけではないため、Core/Containers が候補として確認する。
- `StatisticsSnapshot.h`（Editor）と `UIContext.h`（Runtime）は Root が登録する `Core/Memory/AllocationMeasurement.h` を include する。後者には `UIContext::MeasureAllocations` から Root 登録の scope 実装を呼ぶ経路がある。既存 Root 実行ファイルを使った該当回帰は通過。ライブラリ単体リンクや計測設定差は未確認で、Core/Diagnostics と UI/Editor が所有境界を確認する候補。静的な include と ProjectReference の区別を維持する。
- Python 3.12 で固定 SHA の Markdown／JSON を2回生成してハッシュが一致した。コメント・行継続・条件分岐・マクロ include と、SCC／到達性の小規模ケースも確認した。外部／生成／条件付き include の境界はレポートに記載。
- MSVC x64 の既存実行ファイルを再利用した。CSV00 ビルド時の `40de425d` と固定基準の差分を照合し、今回実行した製品ソースと既存テストの入力ソースに差分がないことを確認した。Math／Geometry 13本ずつと、MAC、電磁場、Multigrid、数値格子、線形ソルバーを両構成で再実行した。Debug では SceneGraph、Scene Transform、Animation／Character Animation、Explicit Frame、SoftBody Integrated、メモリコンテナ、SPH、Thermal Grid、Editor Viewport も通過した。既存実行は Debug 28件、Release 18件、終了コードはすべて0。
- Debug 起動時の JobSystem などは `Root.exe --diagnostics-trace=.` が self-test 群の後の診断初期化に到達したマーカーを確認した。指定先をディレクトリにしたため、意図した終了コード1。glTF 階層テストは起動入口が未登録だったので、固定基準から `GltfNodeHierarchySelfTests.cpp`、`NodeHierarchy.cpp`、`GlbReader.cpp`、`JsonParser.cpp`、`JsonLexicalReader.cpp` と一時 main を Debug でビルドし、警告0件・終了コード0を確認した。ログと graph JSON は `artifacts/csv06/`。Raven 本体の再ビルド、GPU 実機、後続の全スイートは未実施。

## 7. CS0 完了ゲート

| ID | CSV06 時点の判定 | CSV07 へ持ち越す対象 |
|---|---|---|
| CS03 | 重点と残存領域の本文を照合し、既存・部分・未確認を明記 | 汎用 Graph、制御対象、機械 FEM／材料モデルなどを Master の候補範囲と優先度へ反映 |
| CS04 | Solver 境界と相互運用の現状維持を CSV05 ADR に記録 | 新規候補の公開 API・所有・数値契約は各マイルストーンの開始前に確定 |
| CS05 | CSV00〜05 の比較を記録。CSV06 で関連 assertion と選定回帰に絞って照合 | 固定基準の全 Math／Geometry／Physics 回帰、GPU や個別未実行入口の扱い |
| CS06 | 既存の階層探索、DDG、Tensor、最適化・信号機能などの重複候補を整理 | Master の候補から対象機能の重複を除き、拡張だけを計画化 |
| CS07 | 追跡 C/C++ とプロジェクト登録から静的依存を再現。禁止依存なし、既存境界候補を記録 | 条件付き・外部依存に対する構成別検証、Root 登録の計測コードの所有と単体リンク |
| CS08 | Master の決定待ち | CSV07 で上記の保留・検証を扱い、ユーザー承認後に CS0 の最終状態を更新 |

上表は CSV06 の持ち越し時点。CSV07 での判定と検証結果は次節に記録する。

## 8. CSV07 — CS0 最終判定案

固定基準 `29cb87a8d787733e7f43c2031cf545e2ef92d881`（CSV06 マージ後の `master`）。**CS0 の技術的な完了条件は充足。完了記録と [Master Roadmap](Raven_Computational_Science_Roadmap.md) の採用はユーザー承認待ち。** 承認までは CS0 を Partial とする。開発フェーズの未実装候補は、CS0 では既存資産・重複・依存および検証条件を確定する対象とし、個別実装の完了条件は Master の各 Phase に明記する。

| CS0 ゲート | 判定根拠 |
|---|---|
| CS03 実装対応 | 第6節で Graph／Control／Continuum と数値系の実装・部分・未確認を照合。未確認項目に調査先と優先度を付け、Master の候補に対応づけた |
| CS04 責務と契約 | [CSV05 ADR](Raven_Computational_Science_CS0_Solver_Results.md) に既存 Solver の境界、採用しなかった案、再検討条件を記録。Math／Foundation から Physics／Runtime に依存しない |
| CS05 テストと計測 | 固定基準から下記の Debug／Release 回帰を再実行。CSV00〜04 の結果と、追加 GPU 検証、ベンチマークの実行範囲を区別して記録した |
| CS06 重複 | 階層探索、既存線形解法・最適化、Topology／DDG、Tensor・XPBD、RNG／FFT を既存資産に位置づけた。Master に残すのは対象を限定した拡張で、既存 roadmap が担当する実装は引き続きそちらに置く |
| CS07 依存 | 固定 SHA のグラフは CSV06 とコミット識別子以外が一致した。禁止依存と ProjectReference 循環は検出なし。残っていた include 順と provider の検証結果を下記に記録。Root アプリのサポート経路に未解決の依存は確認されなかった |

### 再検証結果

| 検証 | MSVC x64 Debug | MSVC x64 Release |
|---|---|---|
| Raven 本体 | 増分ビルド成功、警告0件 | 増分ビルド成功、警告0件 |
| 登録済み Math／Geometry／cross-solver | 39実行ファイルすべて成功、警告0件 | 39実行ファイルすべて成功。CSV00 と同じ既存の C4723 警告5件 |
| Runtime の CLI 回帰 | 27件成功。起動時 self-test 完走マーカーも確認 | 14件成功 |
| CSV03 の演算子計数 | 成功・失敗の計数ケース通過 | 同じ計数ケースと32経路の計測が通過 |
| CSV04 の workspace／割当 | 計数と別 workspace の並行検証が通過 | 計数・時間測定の20段階と別 workspace の並行検証が通過 |
| OpenGL GPU | 今回未実行 | NVIDIA GeForce RTX 3080 で GPU SPH と GPU Grid Fluid／SDF の2件が成功 |

- Raven 本体は `scripts/build-windows.ps1 -Configuration <Debug/Release> -Platform x64 -SkipBootstrap` を実行した。既存の MSBuild 出力を再利用するため、固定基準と製品ソース、解決対象のプロジェクト、ビルドスクリプトに差分がない CSV00 checkout を使用した。プロジェクトの既定は MSVC v143。Math／Geometry は CSV07 checkout で MSVC 19.51.36260.0 を使用し、`scripts/test-windows-math.ps1` の登録済みテストコマンドを `GeometryVolumetricTests` まで切り出して実行。標準のテスト群と cross-solver を含む。後続の既存純性能ベンチマークと任意の Strict バリアントは今回再実行せず、CSV03／04 は専用スイッチで再実行した。
- 共通の Runtime 14件は重心・保存則・質量特性、熱・AMR・Multigrid・CPU 実行、MAC、線形ソルバー、格子微分・数値格子、Yee FDTD、電磁場。Debug は剛体・ラグドールの領域回帰、SoftBody・Explicit Frame、Scene・衝突・SPH・Animation・Character、メモリ・Viewport の13件を追加。起動時は `--diagnostics-trace=.` により self-test 群の終了後の診断マーカーを確認し、意図した終了コード1で止めた。
- `HandlePool.h` と `WeakHandle.h` をそれぞれ単独の最初の include とした小さな C++ 実行ファイルを Debug／Release でビルド・実行。生成、弱参照、消去後の失効が4件すべて成功した。相互 include は確認済みの構成として記録し、ファイル分割は行わない。
- 計測 provider は Root が所有する。Release で `AllocationMeasurement.cpp` と小さな利用側をリンクし、通常設定では計測無効、`RAVEN_ENABLE_ALLOCATION_MEASUREMENT=1` では `new/delete` の件数・バイト数と入れ子 scope の復元を確認した。provider を省く負の照合は想定どおり LNK2019 になった。Root アプリの通常 Debug／Release のリンクは成功。独立埋め込み用 Runtime のリンク契約や計測版アプリ全体は別用途の検証とし、今回の Root アプリ基準には含めない。
- GPU 実行は Release の `--test-gpu-sph`／`--test-gpu-sdf-fluid`。Vulkan／DirectX 12 の GPU 実機経路と全ドライバ構成は未検証。GPU 固有拡張を進める際は該当バックエンドで別途検証する。実行済み CPU／OpenGL 基準から他の GPU バックエンドの可否は推定しない。
- CSV07 のログは専用作業ツリーの `artifacts/csv07/` と `artifacts/math/linear-solver*/`、本体ビルドログは CSV00 checkout の `artifacts/csv07-build-{Debug,Release}.log` を参照。製品コードの変更はない。
