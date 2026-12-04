# Grid / Storage Policy

## 現状
GridGeometry、GridLayout、FieldView<T>を維持する。GridLayoutはCell/Face/Edge配置と軸を明示。FieldViewは非所有でstrideを持つ。SparseTileGridは固定8³ active tile、1セル面halo、ゼロ背景、double、7点Laplacianを持つCPU参照実装。AMRDiffusion1Dは固定2:1パッチの保存型参照実装。

## 目標
Geometry（原点、幅、解像度）、Layout（配置、stride）、Storage（所有）、View（非所有）、Boundary（領域外とinactive）、Stencil（演算）を分離する。Viewの寿命は所有側が保証し、再確保・regrid時に無効化する。Read/Write/Tile/Haloの能力を小さなConceptで表現し、全格子に同じ機能を強制しない。

Denseは連続アクセスを優先し、Sparseはタイル内の連続ループを利用する。SparseTileGrid::ApplyLaplacianを互換Wrapperとして維持しつつ、halo準備とStencilを分離する。inactiveゼロと物理Dirichletを同一視しない。面haloだけで足りない補間には辺・角の契約を追加する。

## Sparse拡張
active追加削除 → pool → index → halo → gradient/divergence → advection → Poisson → GPU resource → Fluid統合。更新前に必要な隣接領域を確保し、並列実行中はactive集合を固定する。占有率、halo費用、再配置費用を測定しDense切替を判断する。

## AMR拡張
AMRHierarchyは実行時のLevel/Patch管理、AMRPatchは局所格子、Refinementは細分化判定、Transferはprolongation/restriction、FluxRegisterは積算界面流束、HaloExchangeは境界交換を担当。粗細格子のセル平均、体積重み、時間同期、覆われた粗セルの二重計上防止を契約化する。
固定1D回帰 → Patch分離 → Transfer整理 → 固定2D → 固定3D → FluxRegister/Refluxing共通化 → 多階層 → refinement/coarsening → regridding → Thermal/Fluid → GPU。保存則は固定Patch段階から検証する。

Sparseは計算領域削減、AMRは局所解像度変更が目的。単一万能Gridへ統合しない。AMRの性能は同等誤差の一様格子と比較する。
