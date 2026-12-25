# Physics Numerical Architecture Refactoring Roadmap

状態: 採用範囲の Phase 0〜10 完了（[実装進捗](ImplementationProgress.md) の各検証記録を参照）。設計基準: 0ff34ce68a266702b70ab58db92e53c9c656e2a1。2026-12-25 の現行責務整理は [横断設計](../Architecture/PhysicsSubsystemIntegration.md) を参照。
従来の数値物理基盤Phase 0〜11とは別の設計修正Phase 0〜10。既存実装・検証履歴を維持する。

## 1. 最終目標
[Physics Architecture](../Architecture/PhysicsArchitecture.md) の6層設計。上位は粗粒度動的dispatch、下位は静的Kernel、GridとExecutionは独立軸。

## 2. 全体計画
Phase 0→1→2→3→4→5→6→7→8→9→10。各Phaseを小さな承認済みマイルストーンに分ける。既存経路→新規参照経路→比較→切替→旧経路整理。

## 3. Phase 0: 現行実装の保護
- [x] 既存ロードマップと基準コミット、ビルド設定、テスト入口を記録。
- [x] 格子、微分、線形、熱、電磁気、MAC、AMR、GPU、World回帰を再確認。
- [x] Releaseで時間、残差、誤差、反復数、メモリ、転送量を取得。
完了条件: 再現可能な基準と許容誤差。非目標: API変更。

[Phase 0 ベースライン](PhysicsNumericalArchitecturePhase0Baseline.md) に実測コミット、回帰の合格条件、Release の計測値を記録した。

## 4. Phase 1: 階層追加・責務境界
- [x] Core/Grid/Boundary/Operators/Interpolation/Transport/Linear/Executionの依存を棚卸し。
- [x] Domain→Numericalの一方向依存、World/Domain/Solver境界を明文化。
- [x] 新規ファイルだけ段階的に配置し、循環includeを確認。
完了条件: 責務表、依存図、既存ビルド維持。World/RHIの全面変更はしない。

[Phase 1 の責務表・依存図・静的確認](../Architecture/PhysicsNumericalArchitecturePhase1Boundaries.md) と [ビルド・回帰結果](ImplementationProgress.md#phase-1-の検証記録) を記録した。

## 5. Phase 2: Grid / Storage Policy
- [x] NumericalConcepts.h、GridConcepts.hの最小契約。
- [x] FieldViewとDenseGridViewの非所有アクセス、配置、stride、寿命を整理。
- [x] SparseTileGridのTileView、halo、inactive policyを分離。
- [x] ApplyLaplacianを互換入口として演算責務を外へ移す。
完了条件: 同一境界条件のDense/Sparse比較、halo・不正入力・寿命の検証。動的AMRは非目標。

[Grid / Storage の契約](../Architecture/GridStoragePolicy.md#phase-2-の契約) と [Phase 2 の検証記録](ImplementationProgress.md#phase-2-の検証記録) を参照。

## 6. Phase 3: Differential Operators
- [x] Checked APIと内部Stencilを分離。
- [x] Gradient/Divergence/Curl/Laplacianを配置別関数テンプレートへ段階移行。
- [x] CentralDifference、Laplacian7Point等を必要に応じPolicy化。
- [x] 内部セルと境界セルの経路を分け、Dense/Sparse固有高速経路を計測。
完了条件: 解析解収束、適用可能な離散恒等式、既存境界符号と結果を維持。

[微分演算の契約](../Architecture/NumericalArchitecture.md#phase-3-の微分演算) と [Phase 3 の検証記録](ImplementationProgress.md#phase-3-の検証記録) を参照。

## 7. Phase 4: Interpolation / Transport
- [x] Linear/Bilinear/Trilinear補間とGridSamplingを整理。
- [x] Upwind/SemiLagrangian/ConservativeFluxのScheme契約。
- [x] 移流・拡散の安定条件、面流束の逆符号更新、失敗時保持を維持。
完了条件: 補間再現性、熱収支、移流誤差、安定限界の回帰。

[補間・輸送の契約](../Architecture/NumericalArchitecture.md#phase-4-の補間と輸送) と [Phase 4 の検証記録](ImplementationProgress.md#phase-4-の検証記録) を参照。

## 8. Phase 5: LinearSolver
- [x] LinearOperator Concept、Workspace、Options、Resultの責務分離。
- [x] 静的Jacobi/CG/PCGとPreconditioner契約。
- [x] 既存virtual Solve/Applyを互換経路として維持し、必要な場合のみ静的経路へ。
- [x] Multigridのsmoother/transferを独立評価。
完了条件: SPD、零空間、残差、失敗状態、同等誤差で性能比較。

[線形ソルバーの契約](../Architecture/NumericalArchitecture.md#phase-5-の線形ソルバー) と [Phase 5 の検証記録](ImplementationProgress.md#phase-5-の検証記録) を参照。

## 9. Phase 6: CPU Execution
- [x] Serial参照、SIMD、Jobsの順で導入。
- [x] 連続stride、tail、alignment、競合、縮約、作業領域再利用を検証。
完了条件: 数値一致、サイズ別性能と並列固定費の記録。

[CPU 内積の契約](../Architecture/ExecutionBackend.md#phase-6-の-cpu-内積) と [Phase 6 の検証記録](ImplementationProgress.md#phase-6-の検証記録) を参照。

## 10. Phase 7: GPU Execution
- [x] GPUGridPoissonの既存契約を保ち、計画とリソース管理を整理。
- [x] stencil/reduction、GPU PCG、Multigridを必要順に検討。
- [x] CPU/GPU精度、barrier、寿命、転送、readbackを検証。
完了条件: 対応RHIで回帰、同等誤差の性能記録。全CPUテンプレートのShader化は非目標。

[GPU Poisson 実行契約](../Architecture/ExecutionBackend.md#phase-7-の-gpu-poisson-実行契約) と [Phase 7 の検証記録](ImplementationProgress.md#phase-7-の検証記録) を参照。

## 11. Phase 8: Domain統合
- [x] Thermal、Fluid、Electromagnetismを適合する数値経路へ段階移行。
- [x] MAC/Yee配置、材料、単位、連成時刻・世代を維持。
完了条件: 熱・電磁気・流体・World回帰、保存則と既存公開API維持。

[Domain 統合の契約](../Architecture/PhysicsArchitecture.md#phase-8-の-domain-統合) と [Phase 8 の検証記録](ImplementationProgress.md#phase-8-の検証記録) を参照。

## 12. Phase 9: Sparse / AMR
[Grid Storage Policy](../Architecture/GridStoragePolicy.md) の順序に従う。
- [x] 動的active tile、pool、index、halo、微分、移流、Poisson、GPU、Fluid。
  - [x] アクティブタイルの追加・削除。[動的タイルの契約](../Architecture/GridStoragePolicy.md#phase-9-の動的タイル) · [検証記録](ImplementationProgress.md#phase-9-の検証記録)
  - [x] タイルのプール化と疎な索引。[検証記録](ImplementationProgress.md#sparse-タイルのプール化と索引)
  - [x] 面 halo の差分更新。[設計](../Architecture/GridStoragePolicy.md#phase-9-の面-halo-更新)・[検証記録](ImplementationProgress.md#sparse-の面-halo-差分更新)
  - [x] Sparse の勾配・発散。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-sparse-勾配発散)・[検証記録](ImplementationProgress.md#sparse-の勾配発散)
  - [x] Sparse のスカラー移流。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-sparse-スカラー移流)・[検証記録](ImplementationProgress.md#sparse-のスカラー移流)
  - [x] Sparse の Poisson 求解。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-sparse-poisson-求解)・[検証記録](ImplementationProgress.md#sparse-の-poisson-求解)
  - [x] Sparse の GPU リソース。[設計](../Architecture/ExecutionBackend.md#phase-9-の-sparse-gpu-リソース)・[検証記録](ImplementationProgress.md#sparse-の-gpu-リソース)
  - [x] Sparse の Fluid 統合。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-sparse-fluid-統合)・[検証記録](ImplementationProgress.md#sparse-の-fluid-統合)
- [x] AMR 1D回帰、Patch/Transfer、固定2D/3D、FluxRegister、多階層、動的regrid、Domain/GPU。
  - [x] AMR 1D 回帰。[契約](../Architecture/GridStoragePolicy.md#phase-9-の-amr-1d-回帰)・[検証記録](ImplementationProgress.md#amr-1d-回帰)
  - [x] AMR の Patch・Transfer 分離。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-amr-patchtransfer)・[検証記録](ImplementationProgress.md#amr-の-patchtransfer-分離)
  - [x] 固定 2D AMR。[設計](../Architecture/GridStoragePolicy.md#phase-9-の固定-2d-amr)・[検証記録](ImplementationProgress.md#固定-2d-amr)
  - [x] 固定 3D AMR。[設計](../Architecture/GridStoragePolicy.md#phase-9-の固定-3d-amr)・[検証記録](ImplementationProgress.md#固定-3d-amr)
  - [x] FluxRegister と Refluxing の共通化。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-fluxregister-と-refluxing)・[検証記録](ImplementationProgress.md#fluxregister-と-refluxing-の共通化)
  - [x] 一次元の固定 AMR 多階層化。[設計](../Architecture/GridStoragePolicy.md#phase-9-の固定-amr-多階層化)・[検証記録](ImplementationProgress.md#固定-amr-多階層化)
  - [x] 一次元 AMR の細分化・粗視化。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-amr-細分化粗視化)・[検証記録](ImplementationProgress.md#amr-の細分化粗視化)
  - [x] 一次元 AMR の動的 regrid。[設計](../Architecture/GridStoragePolicy.md#phase-9-の一次元-amr-動的-regrid)・[検証記録](ImplementationProgress.md#amr-の動的-regrid)
  - [x] 一次元 AMR の Thermal・Fluid 統合。[設計](../Architecture/GridStoragePolicy.md#phase-9-の-amr-thermalfluid-統合)・[検証記録](ImplementationProgress.md#amr-の-thermalfluid-統合)
  - [x] 一次元 AMR の GPU リソース。[設計](../Architecture/ExecutionBackend.md#phase-9-の一次元-amr-gpu-リソース)・[検証記録](ImplementationProgress.md#amr-の-gpu-リソース)
  - [x] 一次元 AMR の GPU 拡散・流束補正（固定2階層）。[設計](../Architecture/ExecutionBackend.md#phase-9-の一次元-amr-gpu-拡散)・[検証記録](ImplementationProgress.md#amr-の-gpu-拡散流束補正)
完了条件: 同等誤差でメモリ・時間比較、粗細界面の保存、動的領域更新の安全性。[完了検証](ImplementationProgress.md#phase-9-の完了検証)

## 13. Phase 10: 最終検証・Legacy整理
- [x] 階層・依存、静的Hot Loop、Dense/Sparse/AMR、CPU/GPU契約を確認。[検証記録](ImplementationProgress.md#数値基盤の依存関係と実行契約)
- [x] 精度、保存則、性能、メモリ、リポジトリ内の利用箇所を検証。[追加検証と未計測項目](ImplementationProgress.md#精度保存則性能利用箇所の追加検証)
- [x] 旧 API の移行判断と専用高速経路の維持。[Legacy 整理と完了判定](ImplementationProgress.md#legacy-整理と-phase-10-の完了判定)
完了条件: 回帰・性能基準を満たし、不要な二重実装を解消。

## 14. 最終ディレクトリ
[Numerical Architecture](../Architecture/NumericalArchitecture.md) を正本とする。Physics配下の既存Domain、Coupling、Collision、Spatial、Debug、Testsを維持する。

## 15. 静的ポリモーフィズム
[Static Polymorphism](../Architecture/StaticPolymorphism.md) のSP-01〜15を適用する。

## 16. マイルストーン
| ID | Phase | 目標 |
|---|---|---|
| A | 0〜2 | 階層・Grid契約 |
| B | 3〜5 | 静的演算・線形 |
| C | 6〜7 | CPU/GPU実行 |
| D | 8 | Domain統合 |
| E | 9〜10 | Sparse/AMR・最終検証 |

## 17. 目標到達度
以前の定性的評価79/100に対し95以上を目標とした。実測性能や完成率ではなく、再評価は各完了条件と証拠に基づく。静的化とBackend分離を重点とする。

## 18. 初期着手
Phase 0〜2から開始。回帰・性能基準→依存整理→Concepts→FieldView→Sparse責務分離→Dense/Sparse比較。World、LinearSolver、GPUGridPoisson、AMRDiffusion1Dの大規模変更は後段まで保留。

## 19. 最終方針
Physics Model、Numerical Algorithm、Discretization、Grid/Storage、Executionを独立させる。数学的に成立し検証済みの組み合わせだけを提供する。柔軟性、精度、保存則、性能を両立し、テンプレート化そのものを目的としない。

本計画の完了は、計算科学の後続計画や保存則の全候補、多次元動的 AMR、一般化 GPU PCG / Multigrid、外部互換性、実 VRAM のすべてを検証したことを意味しない。後続実装は [計算科学 Master Roadmap](../../../roadmap/new/computational_science/Raven_Computational_Science_Roadmap.md) と [保存則の現行実装状況](../Conservation/Audit/ConservationImplementationStatus.md) に接続し、独立した計画番号と完了条件を維持する。
