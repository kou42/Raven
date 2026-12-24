# Raven Engine Integration — 利用ガイド

Phase 1〜8 の採用済み API を利用する際の入口と検証例をまとめる。詳細な引数、型、失敗条件は各ヘッダーと下記 Baseline を参照する。例として挙げる既存テストは公開契約と独立参照を実際に利用する。

| 分野 | 利用例・入口 | 前提・所有・失敗 |
|---|---|---|
| Graph | Gltf/NodeHierarchy::BuildFromJson → NodeHierarchyGraphView → BreadthFirstSearch/TopologicalSort。GraphGltfIntegrationTests.cpp | forest 検証後に借用。所有元の寿命内に使用。NodeHierarchy 構造変更時にはviewを再構築 |
| Numerical | Math/Numerical/LinearAlgebra/GmresSolver.h の SolveMatrixFreeGMRES と GmresWorkspace。AdvancedNumericalTransportTests.cpp | operator・rhs・solution・workspace の次元を一致させる。Convergedと真残差で結果を採用 |
| Optimization | MinimizeNewtonCG、Geometry/Sampling/Sampling.h の OptimizeCvt2D。LargeScaleOptimizationCvtTests.cpp | 目的関数と勾配/HVPに同一変数順・単位を使用。局所解、制約、評価失敗と最後の受理点を確認 |
| DEC | Geometry/DECの DecComplex/DecComplex3D、DecPoisson。DecPoissonTests.cpp、DecPoisson3DTests.cpp | 頂点/辺/面向き、双対量、境界条件、零空間。退化メッシュの拒否契約に従う |
| Continuum | Physics/Continuum、ContinuumElasticityTests.cpp の VolumeAsset → BuildVolumeRestData → AssembleLinearElasticStiffness | m、kg、Pa、固定DOF、向き付きtet。微小ひずみと有限変形の応力尺度に注意 |
| Control | CharacterHorizontalVelocityControl、SkinnedRagdollRuntime の opt-in、ControlAdvancedTests.cpp | dt秒、各controllerの独立状態、入力飽和・reset。既定Asset設定とRuntime状態を分離 |
| Stochastic | Math/Stochastic、LangevinParticle、GPUStochasticEnsemble。StochasticLangevinTests.cpp、GPUStochasticIntegrationTests.cpp | seed/stream、step、分布条件。独立数値実験、ensembleの準備・Record・同期・readback・破棄 |
| Signal | Math/Signal、GPUFourierTransform、GPUFFTConvolution、BakeAnimationPosition。AdvancedSignalPipelineTests.cpp、GPUSignalIntegrationTests.cpp、AnimationSignalBakeIntegrationTests.cpp | Hz、sample count、padding、group delay、prepared状態。GPU N≤256、linear convolutionのzero pad、Animation単一Transform position |

## Solver選択と診断

| 問題 | 既存選択肢 |
|---|---|
| SPD | CG/PCG |
| 対称不定値 | MINRES（SPD前処理） |
| 非対称 | GMRES、メモリ条件に応じてBiCGSTAB |
| 長方形最小二乗 | LSQR/LSMR（転置作用必須） |
| 固有値 | Lanczos（対称）、Arnoldi（一般） |

CPU solverでは真残差、停止理由、反復数、workspaceを記録する。前処理失敗、無効入力、反復上限を確認してから出力を使用する。既存solver経路の切替には行列性質の保証元を確認する。

## 実行

PowerShell 7（pwsh）でrepo rootへ移動して実行する。Visual Studio C++ x64 toolchain、既存bootstrap、GPU試験時は対応するVulkan SDKと実機が必要。

    ./scripts/test-windows-engine-integration.ps1 -Configuration Debug,Release
    ./scripts/test-windows-engine-integration.ps1 -Configuration Debug -Phase EI01 -SkipBuild -SkipPerformance
    ./scripts/test-windows-advanced-signal.ps1 -Configuration Release
    ./scripts/test-windows-gpu.ps1 -Configuration Release -SkipBootstrap

集約runnerは独立suiteの終了コード・ログ・選択構成を記録する。結果の full selection と個別suiteの成功を確認する。手動GUI検証や未対応fixtureは [EI00 Baseline](Raven_Engine_Integration_EI00_Baseline.md) の判定基準に沿って記録する。

CPUの再利用可能なworkspaceやFFT planは準備後に入力ごと再利用し、同じ可変状態を並列に共有しない。GPUの提出済みcommandとRHI資源の寿命はfence完了まで保持し、失敗したRecordの結果を後続処理へ渡さない。AnimationClipをAnimatorで再生する場合はshared ownershipを利用し、Loop/時刻・出力keyをRuntime契約に合わせる。

既存採用条件・閾値・未検証範囲と最新実績は [Engine Integration Roadmap](Raven_Engine_Integration_Roadmap.md) と [Master Roadmap](Raven_Computational_Science_Roadmap.md) を参照する。

## 追加検証の再現

GPUテストをビルドし、shaderを生成した後、リポジトリの `Root/Root` から以下を実行する。Debugの場合は実行ファイルの構成名を変更する。

    ../x64/Release/RavenUIGPUTests.exe --integration-gpu-recovery
    ../x64/Release/RavenUIGPUTests.exe --integration-asset-contact
    ../x64/Release/RavenUIGPUTests.exe --integration-asset-gravity

先頭2件はGPU scriptで実行する。最後のコマンドは自由重力下の診断用で、現状は速度・位置の上限超過によりexit 1となる。対象の設定と実測値は [Engine Integration Roadmap §8](Raven_Engine_Integration_Roadmap.md) を参照。
