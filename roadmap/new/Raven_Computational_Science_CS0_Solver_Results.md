# Raven CS0 Solver Results

## CSV00 基準

- 基準 `40de425dc52b5900094c233e2413182d386bef8b`（GitHub `master`）。基準実行は作成直後の専用 worktree で `git status --porcelain` が空であることを確認して開始した。
- Windows x64、Intel Core i9-10900K @ 3.70 GHz。Math テストは MSVC 19.51.36260.0、`/std:c++latest`。Debug は `/Od /Zi /MTd /D_DEBUG`、Release は `/O2 /DNDEBUG`。Raven 本体はプロジェクト既定の v143（MSVC 19.44.35229.0、`/std:c++23preview`）。
- Math の `MathExpansionPhase3Tests` は `scripts/test-windows-math.ps1` から実行する。Physics の `RunPhysicsFieldSelfTests` は Debug 起動時に電位場・温度場のテストを呼び、`PhysicsFieldSelfTests.cpp` は `Raven.Root.Items.props` と `Root.vcxproj.filters` に登録済み。線形ソルバーには `Root.exe --test-linear-solver` がある。
- CSV00 は `Root/Tests/Support/LinearSolverFixture.h` に fixture と演算子の宣言、`Root/Tests/LinearSolverCrossValidationTests.cpp` に実装と検証を置く。`scripts/test-windows-math.ps1` はこれを C++23 の単体実行ファイルとしてビルドする。Math と Physics の演算子 concept をコンパイル時に確認し、製品ターゲット間のリンク依存は追加しない。

## 共通 SPD fixture

| ケース | サイズ | 境界・構成 | SPD の根拠 |
|---|---:|---|---|
| スカラー | 1 | A = [2] | 対角が正 |
| 対角 | 4 | diag(2, 3, 5, 7) | 全対角が正 |
| 非対角 | 3 | 対角 (4, 5, 6)、隣接非対角 −1 | 対称・正対角・狭義対角優位 |
| Poisson 1D | 8 | 内点 8、格子幅 1、同次 Dirichlet | 内点間の差の二乗和に境界隣接点の二乗が加わる。格子が連結なのでゼロベクトルだけが二次形式をゼロにする |
| Poisson 2D | 12 | 内点 4×3、格子幅 1、同次 Dirichlet | 同上 |
| Poisson 3D | 36 | 内点 4×3×3、格子幅 1、同次 Dirichlet | 同上 |
| Gram + shift | 6 | B は 6×6、MT19937 seed `0x43535630`、各要素はエンジン出力 mod 9 − 4、λ = 2 | xᵀAx = ‖Bx‖² + 2‖x‖² |

全ケースの参照解 `x_exact[i]` は 0 始まりで振幅 `i % 7 + 1`、偶数添字を正、奇数添字を負とする。行優先の密行列から列方向の積和で `b = A*x_exact` を生成する。借用型の演算子は行方向の積和で `Apply` を評価し、`GetDiagonal` で同じ格納行列の対角を提供する。初期値は全成分 0、全成分 0.25、`x_exact` の3種類。

fixture 検証は対角、行列の対称性、Cholesky の正ピボット、既知解と直接解の成分ごとの絶対誤差（許容値 1e-12）、Poisson の境界・隣接を確認する。純 Neumann 系は対象外。CG / PCG の停止閾値や数値比較は CSV01 で扱う。

## 実行記録

基準実行のコマンド

```powershell
./scripts/test-windows-math.ps1 -Configuration Debug
./scripts/test-windows-math.ps1 -Configuration Release
./scripts/build-windows.ps1 -Configuration Debug -Platform x64
./scripts/build-windows.ps1 -Configuration Release -Platform x64 -SkipBootstrap
```

| 検証 | Debug x64 | Release x64 |
|---|---|---|
| 基準 Math / Geometry | テスト38本成功、警告0件。後続の既存ベンチマークは `GeometryVoronoiBenchmarks` 実行中に手動停止し、スクリプトは終了コード1 | テスト38本・既存ベンチマーク16本、終了コード0。既存 C4723 警告5件 |
| 基準 Raven 本体 | 終了コード0。既存のコンパイラ／リンカ警告20件 | 終了コード0、警告0件 |
| 基準 `Root.exe --test-linear-solver` | 終了コード0、成功メッセージ確認 | 終了コード0、成功メッセージ確認 |
| 基準 Debug 起動 `RunPhysicsFieldSelfTests` | 電位場・温度場テスト後の診断初期化まで到達 | Debug 起動時のみ |
| CSV00 追加 fixture | 7件成功、終了コード0、警告0件 | 7件成功、終了コード0、警告0件 |

Raven の実行時作業ディレクトリは `Root/Root`。Debug 起動検証では `../x64/Debug/Root.exe --diagnostics-trace=.` を使用した。指定先はディレクトリなので、起動時 self-test 群の後にあるトレース初期化で `Could not open diagnostics trace file.` を出力して終了コード1で停止する。GUI 初期化前にこのメッセージまで到達したことを、起動時 self-test 完走の判定に使った。

追加 fixture は `vcvars64.bat` 初期化後、`test-windows-math.ps1` と同じ構成フラグで `cl /I Root/Root Root/Tests/LinearSolverCrossValidationTests.cpp` 相当の単体ビルドと実行を行った。登録を追加した PowerShell スクリプトは構文検査済み。既存スイート全体の実行ログは固定した基準 SHA のもの。

ローカルログは `artifacts/math/{Debug,Release}/{build,tests,benchmarks}.log`、`artifacts/logs/windows-application-*-x64.log`、`artifacts/csv00-{fixture,linear}-*.log`、`artifacts/csv00-field-debug.log`。

次は CSV01 で Math / Physics の CG・PCG に同じ fixture を与え、独立真残差・解誤差・反復数を比較する。
