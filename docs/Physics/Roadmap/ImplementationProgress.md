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
| 2 | VERIFIED |
| 3 | VERIFIED |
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

## Phase 2 の検証記録

- 基準は Phase 0・1 を取り込んだ `826d2e95`。格子ビューの型制約と所有権、面 halo、互換入口と演算の責務を記録した。[Grid / Storage Policy](../Architecture/GridStoragePolicy.md#phase-2-の契約)
- Windows の Visual Studio 18 Community で Debug x64 と Release x64 をビルドし、両方とも終了コード 0。警告はスクリプトの報告値で Debug 40件、Release 20件。
- Debug の `--test-numerical-grid`、`--test-adaptive-grid`、`--test-grid-differential`、`--test-linear-solver`、`--test-mac-fluid` がすべて合格。Dense の面配置・stride・const 性・参照先、Sparse の全3軸の面 halo・inactive 領域・入力順・異方セル幅・不正入力時の出力保持を確認した。
- `structure.txt` は Raven のソースツリー1,173ファイル・122ディレクトリと一致した。新規8ファイルを Visual Studio に登録し、数値層の31ファイルから辿った37ファイルで循環 include と Scene・個別 Domain への逆依存は0件だった。

Release の `--benchmark-sparse-tiles` は 96³ 格子、1回のウォームアップ後の5回の中央値。Dense と Sparse の出力は全3ケースで一致した。

| Active / 全タイル | Dense Apply (ms) | Sparse Apply (ms) |
| ---: | ---: | ---: |
| 27 / 1,728 | 1.2804 | 0.0661 |
| 216 / 1,728 | 1.2597 | 0.6108 |
| 1,728 / 1,728 | 1.1778 | 7.4765 |

## Phase 3 の検証記録

- 基準は Phase 2 を取り込んだ `93108694`。配置別の内部ステンシル、境界検証、Dense と Sparse の比較条件を記録した。[数値層の微分演算](../Architecture/NumericalArchitecture.md#phase-3-の微分演算)
- Visual Studio 18 Community で Debug x64 と Release x64 はともに終了コード 0。ビルドスクリプトの警告報告値は Debug 40件、Release 20件。
- Debug の格子、Sparse/AMR、微分、線形、マルチグリッド、MAC、Yee FDTD の7件が合格。微分の周期 Laplacian 誤差比は 3.92696、Dirichlet 面勾配の誤差比は 1.99518。離散恒等式、連続・stride 付きビューの整合、周期ペア不整合、非有限境界値、単一セル軸、MAC 外周辺も確認した。
- `structure.txt` は追跡対象の Raven ファイル1,175件・122ディレクトリに一致。2ファイルを Visual Studio に登録し、数値層から到達する39ファイルで循環 include と Scene・個別 Domain への逆依存は0件。

`Root/Root` から `../x64/Release/Root.exe --benchmark-grid-differential` を実行。格子は 48³、セル幅は (0.5, 1.0, 2.0)、active タイル216個。外周セルの中心値をゼロにし、Dense のゼロ Dirichlet と Sparse のゼロ背景で同じ外側サンプルを使う。全110,592セルの最大絶対差は0（許容値 1e-12）。以下は1回のウォームアップ後、5回の中央値。

| 経路 | セル数 | ns/セル |
| --- | ---: | ---: |
| Dense 内部（公開 API の検証込み） | 97,336 | 49.901 |
| Dense 境界（公開 API の検証込み） | 13,256 | 74.796 |
| Sparse 全タイル（面 halo の準備込み） | 110,592 | 6.783 |

入力・出力の確保は計測区間外。Dense はセル単位、Sparse はタイル群への一括適用のため、数値は各公開入口の実行コストを表す。

## 更新記録テンプレート
Task ID / Phase / 状態 / コミット / 対象ファイル / ビルド設定 / テスト・結果 / 計測条件・値 / 未検証事項 / 次の課題。
