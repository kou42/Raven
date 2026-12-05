# Implementation Progress

基準: 0ff34ce68a266702b70ab58db92e53c9c656e2a1
基準時点の棚卸しと、設計修正 Phase ごとの検証結果を記録する。

## ステータス
NOT_STARTED / IN_PROGRESS / IMPLEMENTED（検証未完了） / VERIFIED（実装・検証完了） / BLOCKED / DEFERRED。
設計修正Phaseの進捗は既存機能の有無と区別する。

| Phase | 状態 |
|---|---|
| 0 | NOT_STARTED |
| 1 | VERIFIED |
| 2 | NOT_STARTED |
| 3 | NOT_STARTED |
| 4 | NOT_STARTED |
| 5 | NOT_STARTED |
| 6 | NOT_STARTED |
| 7 | NOT_STARTED |
| 8 | NOT_STARTED |
| 9 | NOT_STARTED |
| 10 | NOT_STARTED |

## 基準時点の既存資産
| 対象 | 確認事項 |
|---|---|
| PhysicsSimulationWorld | Domain統合・非所有SoftBody Registry |
| GridLayout / FieldView | 配置・stride・非所有View |
| GridDifferential | doubleのGradient/Divergence/Curl/Laplacian |
| LinearSolver | virtual LinearOperator、Jacobi/CG/PCG、Workspace |
| GPUGridPoisson | FP32固定反復Jacobi、RHI Compute |
| SparseTileGrid | 固定8³ tile、面halo、ゼロ背景 |
| AMRDiffusion1D | 固定2:1パッチ、保存型界面流束 |

[既存ロードマップ](../../../roadmap/new/Raven_NumericalPhysicsCore_Roadmap.md) はDebug/Release x64、adaptive-grid等の過去の成功を記録している。今回の独立再検証ではない。既存Phase 11の計測では低占有率Sparseが有利、100%ではDenseが有利。動的tile、複数Patch、同等誤差AMR性能は未検証。

## Phase 1 の検証記録

- 検証対象は 07416a07d109d5c8057bb5361d7f660e07f7085a。
- 現行の責務表、依存図、Core と Interpolation の配置を追加。数値層の23ファイルから到達する Raven ファイル29件に include の循環や Scene・個別 Domain への逆依存はなかった。[Phase 1 の責務と依存関係](../Architecture/PhysicsNumericalArchitecturePhase1Boundaries.md)
- Windows の Visual Studio 18 Community で Debug x64 と Release x64 のビルドに成功。既存のコンパイラ・リンカ警告はビルドスクリプトの報告値で Debug 40件、Release 20件。
- Debug の回帰は10件合格。格子、微分、線形、マルチグリッド、熱、静電、Yee FDTD、MAC、Sparse/AMR、PhysicsSimulationWorld を実行した。
- Phase 0 の回帰・性能ベースラインは [PR #445](https://github.com/kou42/Raven/pull/445) を参照。

ビルドはリポジトリ直下で以下を実行する。回帰は Root/Root から ../x64/Debug/Root.exe を使う。

```powershell
./scripts/build-windows.ps1 -Configuration Debug
./scripts/build-windows.ps1 -Configuration Release

Set-Location Root/Root
foreach ($test in 'numerical-grid', 'grid-differential', 'linear-solver', 'multigrid', 'thermal-grid', 'electromagnetism', 'yee-fdtd', 'mac-fluid', 'adaptive-grid') {
    & ../x64/Debug/Root.exe "--test-$test"
    if ($LASTEXITCODE -ne 0) { throw "Regression failed: $test" }
}
& ../x64/Debug/Root.exe --test-scene-simulation PhysicsSimulationWorld
if ($LASTEXITCODE -ne 0) { throw 'Regression failed: PhysicsSimulationWorld' }
```

## 更新記録テンプレート
Task ID / Phase / 状態 / コミット / 対象ファイル / ビルド設定 / テスト・結果 / 計測条件・値 / 未検証事項 / 次の課題。
