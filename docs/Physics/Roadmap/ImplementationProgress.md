# Implementation Progress

基準: 0ff34ce68a266702b70ab58db92e53c9c656e2a1
今回の作業は文書整備のみ。ビルド・テストの再実行なし。

## ステータス
NOT_STARTED / IN_PROGRESS / IMPLEMENTED（検証未完了） / VERIFIED（実装・検証完了） / BLOCKED / DEFERRED。
設計修正Phaseの進捗は既存機能の有無と区別する。

| Phase | 状態 |
|---|---|
| 0 | NOT_STARTED |
| 1 | NOT_STARTED |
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

## 更新記録テンプレート
Task ID / Phase / 状態 / コミット / 対象ファイル / ビルド設定 / テスト・結果 / 計測条件・値 / 未検証事項 / 次の課題。
