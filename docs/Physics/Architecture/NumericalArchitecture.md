# Numerical Architecture

状態: 設計仕様（採用範囲は Phase 0〜10 完了、配置候補と将来項目を含む）。ルート: Root/Root/Raven/Physics/Numerical。現行照合基準: ec386e3a517dd654d96cd22752b647521c0839a2（2026-12-25 JST）。

## 階層追加と責務
| モジュール | 責務 | 依存先 |
|---|---|---|
| Core | 型制約、共通Status | 標準ライブラリ |
| Grid | Geometry、Layout、View、Storage | Core |
| Boundary | 境界値、符号、inactive policy | Core、Grid |
| Operators | Stencil、微分演算 | Grid、Boundary |
| Interpolation | サンプリング、補間 | Grid、Boundary |
| Transport | 移流、拡散、保存型流束 | Operators、Interpolation |
| Linear | 行列フリー演算子、反復法、前処理 | Core、必要なOperators |
| Execution | CPU並列・GPU計画 | 共通契約、既存Job/RHI |

CPUアルゴリズムは実行Policyを注入する。GPU計画は具体的なリソース・コマンドを所有し、CPUのポインタViewをGPUへ渡さない。循環includeを禁止する。

## 最終配置候補
```text
Numerical/
  Core/ NumericalTypes.h NumericalConcepts.h NumericalStatus.h
  Grid/ GridGeometry.h GridLayout.h GridConcepts.h FieldView.h FieldView.inl
        DenseGridView.h SparseTileGrid.h TileView.h
    AMR/ AMRHierarchy.h AMRLevel.h AMRPatch.h AMRTransfer.h
         AMRRefinement.h AMRProlongation.h AMRRestriction.h
         AMRFluxRegister.h AMRHaloExchange.h
  Boundary/ GridBoundary.h BoundaryConcepts.h DirichletBoundary.h
            NeumannBoundary.h PeriodicBoundary.h InactiveTilePolicy.h
  Operators/ GridDifferential.h GridStencil.h StencilConcepts.h
             DenseGridOperators.h SparseGridOperators.h
    Stencil/ CentralDifference.h ForwardDifference.h BackwardDifference.h Laplacian7Point.h
  Interpolation/ InterpolationConcepts.h LinearInterpolation.h
                 BilinearInterpolation.h TrilinearInterpolation.h GridSampling.h
  Transport/ GridTransport.h GridAdvection.h GridDiffusion.h AMRDiffusion1D.h
    Scheme/ Upwind.h SemiLagrangian.h ConservativeFlux.h
  Linear/ LinearOperator.h LinearOperatorConcepts.h LinearSolver.h
          LinearWorkspace.h LinearSolveOptions.h LinearSolveResult.h
          LinearAlgebra.h PoissonOperator.h GeometricMultigrid.h
    Algorithms/ Jacobi.h ConjugateGradient.h PreconditionedCG.h
    Preconditioner/ PreconditionerConcepts.h IdentityPreconditioner.h JacobiPreconditioner.h
  Execution/
    CPU/ CPUExecutionConcepts.h SerialExecution.h SIMDExecution.h ParallelExecution.h
    GPU/ GPUExecutionPlan.h GPUGridResources.h GPUGridPoisson.h GPUGridStencil.h
         GPULinearAlgebra.h GPUGridPCG.h GPUGridMultigrid.h
```

名称は候補。既存ファイルを一括移動せず、各Phaseで必要な型だけ追加する。通常型は .h + .cpp、テンプレートは AGENTS.md に従い .h + .inl。ソース構成変更時は structure.txt、Visual Studio登録とfiltersを更新する。

## 数値契約
MACのセル→面Gradient、面→セルDivergence、Yeeの辺→面Curlを区別する。Laplacianは整合するdiv(grad)として構築する。境界値・法線・流束の符号を保存し、材料係数の選択はDomain側に残す。Checked APIでextent、配置、stride、alias、有限性を確認し、内部Kernelは検証済み入力を受け取る。失敗時の状態保持を既存契約と比較する。

LinearではSPD保証と正曲率を確認し、純Neumannの適合条件・零空間・基準値を維持する。Workspaceを再利用し、停止条件と残差の定義を統一する。GPUの最大絶対残差とCPU L2残差を同一視しない。

## Phase 3 の微分演算

`GridDifferential` の公開 API は配置・添字・境界指定を検証してから内部ステンシルを呼ぶ。内部ステンシルは、検証済みの `FieldView` の参照先と stride を使用する。バッファの生存とアドレスは呼び出し側が保証する。

| 演算 | 経路と契約 |
| --- | --- |
| Gradient | 内部面ではセルから面への正軸差分。境界面では周期ペア、半セル距離の Dirichlet、外向きの Neumann・Flux を扱う。下端は符号を反転し、Flux には面係数を掛けない。 |
| Divergence | 各軸の面配置を検証し、正面と負面の差分をセル中心へ集める。 |
| Curl | Yee の辺→面と MAC の面→辺を入力配置で静的に選択する。MAC の外周辺では領域外の面を参照する必要があるため、既存契約どおり失敗を返す。 |
| Laplacian | 内部セルは線形オフセットを1回計算して軸ごとの stride で6近傍を読む。連続配置と任意 stride を分ける。境界セルと単一セル軸は既存の面勾配から組み立てる。両方で `div(grad)` の差分順を保つ。 |
| Sparse | Phase 2 の固定タイル、ゼロ背景、面 halo、7点ステンシルを使う。 |

周期ペアの整合性は内部セルでも確認する。境界値の有限性はその境界を使用するときに検証する。Sparse のゼロ背景と Dense の Dirichlet を比較する場合は、外側のサンプル値が一致する入力を使う。

## Phase 4 の補間と輸送

| 責務 | 契約 |
| --- | --- |
| 補間 | `InterpolateLinear`、`InterpolateBilinear`、`InterpolateTrilinear` はサンプル値と分数座標を受け取る。多次元補間は X → Y → Z の順で評価する。 |
| 格子サンプリング | `SampleGridTrilinear` は格子座標から配置のオフセットを引き、`FieldView` の stride でサンプルを参照する。軸ごとの周期長が 0 のときは端点でクランプし、正値のときは周期ラップする。非有限座標やサンプル extent を超える周期長は失敗を返す。 |
| Semi-Lagrangian | MAC の Domain が境界を適用した入力速度から面速度を補間し、`TraceSemiLagrangianDeparture` で格子座標の出発点を計算する。出発点で入力を再サンプリングし、新しい速度を作る。周期軸は実セル数を周期長とし、重複する端面は Domain が同期する。 |
| Upwind と保存型面流束 | `ComputeClosedGridTransport` は閉領域の内部面だけを一度ずつ訪れる。上流移流と拡散を合わせた輸送量を両セルへ逆符号で適用し、熱の増減量を返す。 |
| 安定性と公開 | 上流移流と拡散の流出係数の合計はセルごとに 1 以下。安定限界超過や不正入力では増減量を返さない。熱の Domain が熱源と合わせて検証し、成功後に温度を更新する。 |

MAC の Semi-Lagrangian は出発点からサンプル値を得る経路として扱う。熱の保存型輸送は内部面ごとの収支を保持する。両者が使う格子座標と速度の単位は呼び出し側で揃える。MAC の陽的拡散は既存の重み和 0.5 以下の条件を維持する。

## Phase 5 の線形ソルバー

| 責務 | 契約 |
| --- | --- |
| 演算子 | `LinearOperatorLike` はサイズ、行列フリー適用、対角取得、SPD 宣言のシグネチャを検証する。SPD 自体は演算子の構築側が保証し、CG / PCG は正の曲率を反復ごとに確認する。 |
| 解法選択 | `SolveStatic<Method>` は Jacobi・CG・対角 Jacobi 前処理付き CG をコンパイル時に選ぶ。既存の `Solve` は `LinearMethod` を選択し、`LinearOperator` を介して同じ反復コードを使う。 |
| Workspace / Options / Result | Workspace は反復バッファの容量を再利用し、実行中は単一の呼び出しが所有する。Options で反復上限と許容誤差を指定し、Result は停止理由、完了反復数、最後に公開した解の残差を返す。 |
| Jacobi 前処理 | 演算子から対角を取得し、PCG では有限かつ正の対角を要求する。前処理は Workspace の対角を借用し、各成分を対角で割る。Jacobi 反復の対角は有限かつ非ゼロを要求する。 |
| Multigrid | 重み付き Jacobi の平滑化と、区分一定の延長 `P`・その転置による制限 `Pᵀ` をそれぞれ検証する。粗格子の作用素は既存の Galerkin `Pᵀ A P` で、各 V-cycle の前後で平滑化を行う。 |

停止条件は実際に再計算した L2 残差 `||rhs - A*x||₂ <= max(absTol, relTol * ||rhs||₂)`。入力と出力の領域は重ねず、失敗した反復の候補解は公開しない。純 Neumann 系の右辺の適合性と基準値の固定は `PoissonOperator` が扱う。

## 現行配置と Math との境界（2026-12-25）

上記の最終配置は設計候補であり、実ファイル一覧ではない。現在の AMR は Grid と同階層の Numerical/AMR、GPU 実行計画は Execution 直下、CPU 内積は Execution/CPU にある。Core、Boundary、Grid、Operators、Interpolation、Transport、Linear に加え Stochastic がある。配置差の解消だけを目的にファイルを移動しない。

| 現行経路 | 責務・適用範囲 |
|---|---|
| [LinearSolver.h](../../../Root/Root/Raven/Physics/Numerical/Linear/LinearSolver.h) | double の既存互換 Solve / LinearOperator と SolveStatic による Jacobi / CG / PCG、CPU 実行契約。Poisson / MAC / EM などの既存経路を維持。 |
| [Math MatrixFreeSolver.h](../../../Root/Root/Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h) | 物理非依存の浮動小数点汎用演算子と CG / PCG。非対称・不定値・長方形系等に別の Math 解法がある。停止値・状態型・前処理契約は Physics 側と別であり、互換性を仮定しない。 |
| [ImplicitGridTransportOperator.h](../../../Root/Root/Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h) | AN02。閉領域の上流移流・拡散を後退 Euler の行列フリー作用に変換する。移流ありでは一般に非対称。Math の MatrixFreeOperator / GMRES で検証済みとして記録されており、SPD 宣言を要求する Physics の LinearOperatorLike へは登録しない。既存熱・流体の陽的経路の一括置換ではない。 |
| [LangevinParticle.h](../../../Root/Root/Raven/Physics/Numerical/Stochastic/LangevinParticle.h) | ST の自由粒子モデル。SI 質量・緩和率・熱エネルギー、外部乱数増分を用い、Math の SDE / OU 遷移を再利用する。汎用確率アルゴリズムは Math に置く。 |
| [Continuum](../../../Root/Root/Raven/Physics/Continuum) | FEM 要素・材料・全体組立・拘束処理は Continuum が担当し、現行の静的・動的線形 FEM は Math PCG、超弾性は Math 最適化を使用する。格子 Poisson の Layer を無理に通さない。 |

同一の線形問題で両経路の比較を行う場合は、SPD 等の作用素前提、残差ノルム・停止条件、失敗時の出力、前処理、Workspace の寿命、初期値、実行方式、同等誤差での時間・容量を揃える。アルゴリズム名の一致だけで共通化の必要性や性能向上を結論しない。GPU の固定反復・最大絶対残差を CPU の L2 残差と混同しない。

保存型の面流束・Reflux・転送は離散化を担当する Numerical / Coupling に残し、Conservation は同じ SI 単位・時刻・範囲で測定された量と実交換の残差を判定する。線形方程式の求解残差、離散保存残差、物理収支残差は異なる診断であり互いを代用しない。

詳細: [横断設計](PhysicsSubsystemIntegration.md)、[高度数値解析](../../../roadmap/new/computational_science/Raven_Advanced_Numerical_Roadmap.md)、[確率過程](../../../roadmap/new/computational_science/Raven_Stochastic_Roadmap.md)、[連続体力学](../../../roadmap/new/computational_science/Raven_Continuum_Roadmap.md)。
