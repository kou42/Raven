# Numerical Architecture

状態: 目標設計。ルート: Root/Root/Raven/Physics/Numerical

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
