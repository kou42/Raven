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

## CSV01 — CG / PCG 数値比較

基準 `5ddfae0536049e8f7144ed9348df608cc2c6334c`（CSV00 マージ後の `master`）。同じ行優先行列を Math の MatrixFree API と Physics のシリアル `SolveStatic` に渡し、PCG は同じ対角を使用した。製品コードの差分はない。

右辺が非ゼロの場合は Math tolerance に `t = 1e-8`、Physics に `relTol = t, absTol = 0` を設定した。ゼロ右辺では Math は絶対残差に切り替わり、Physics には `relTol = 0, absTol = t` を指定した。独立再計算した真残差は対応する閾値の 1.01 倍以内を要求した。解誤差の閾値は非ゼロ解で `1.01 × t × 条件数上界`、ゼロ解で `1.01 × 10 × t`。条件数上界は表の fixture 順に 1、4、3、33、10、11、300 とした。反復数は観測値として記録した。

### MSVC x64 Debug / Release の実測

正常系112件はすべて `Converged`。全117件で解と計測値は有限だった。以下は両構成で同じ表示値を得た結果。反復数はゼロ初期値、非ゼロ初期値、既知解での初期化、ゼロ右辺の順。非ゼロ右辺の各誤差は最初の3ケースの最大値。ゼロ右辺の相対残差は N/A。

| Fixture | 解法 | 反復数（4ケース） | 真残差 L2 最大 | 相対残差 最大 | 相対解誤差 最大 | ゼロ右辺 真残差 L2 | ゼロ右辺 絶対解誤差 |
|---|---|---|---:|---:|---:|---:|---:|
| scalar | Math CG | 1 / 1 / 0 / 1 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 |
| scalar | Math PCG | 1 / 1 / 0 / 1 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 |
| scalar | Physics CG | 1 / 1 / 0 / 1 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 |
| scalar | Physics PCG | 1 / 1 / 0 / 1 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 |
| diagonal | Math CG | 4 / 4 / 0 / 4 | 7.105e-15 | 2.194e-16 | 1.622e-16 | 9.309e-17 | 1.949e-17 |
| diagonal | Math PCG | 1 / 1 / 0 / 1 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 |
| diagonal | Physics CG | 4 / 4 / 0 / 4 | 1.465e-14 | 4.523e-16 | 3.626e-16 | 1.929e-16 | 2.757e-17 |
| diagonal | Physics PCG | 1 / 1 / 0 / 1 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 | 0.000e+0 |
| coupled 3x3 | Math CG | 2 / 3 / 0 / 3 | 3.553e-15 | 1.413e-16 | 1.187e-16 | 5.175e-17 | 8.175e-18 |
| coupled 3x3 | Math PCG | 3 / 3 / 0 / 3 | 3.582e-15 | 1.425e-16 | 1.223e-16 | 2.683e-16 | 4.850e-17 |
| coupled 3x3 | Physics CG | 2 / 3 / 0 / 3 | 1.884e-15 | 7.495e-17 | 1.187e-16 | 2.761e-17 | 4.671e-18 |
| coupled 3x3 | Physics PCG | 3 / 3 / 0 / 3 | 3.553e-15 | 1.413e-16 | 1.187e-16 | 3.300e-17 | 7.270e-18 |
| Poisson 1D | Math CG | 8 / 8 / 0 / 4 | 5.352e-14 | 1.203e-15 | 1.144e-15 | 9.615e-17 | 3.925e-17 |
| Poisson 1D | Math PCG | 8 / 8 / 0 / 4 | 5.352e-14 | 1.203e-15 | 1.144e-15 | 9.615e-17 | 3.925e-17 |
| Poisson 1D | Physics CG | 8 / 8 / 0 / 4 | 3.405e-13 | 7.656e-15 | 7.563e-15 | 6.580e-16 | 1.982e-16 |
| Poisson 1D | Physics PCG | 8 / 8 / 0 / 4 | 3.405e-13 | 7.656e-15 | 7.563e-15 | 6.580e-16 | 1.982e-16 |
| Poisson 2D | Math CG | 10 / 10 / 0 / 4 | 1.070e-14 | 1.746e-16 | 1.868e-16 | 1.884e-16 | 5.152e-17 |
| Poisson 2D | Math PCG | 10 / 10 / 0 / 4 | 1.070e-14 | 1.746e-16 | 1.868e-16 | 1.884e-16 | 5.152e-17 |
| Poisson 2D | Physics CG | 10 / 10 / 0 / 4 | 6.761e-15 | 1.103e-16 | 1.124e-16 | 1.082e-16 | 4.917e-17 |
| Poisson 2D | Physics PCG | 10 / 10 / 0 / 4 | 6.761e-15 | 1.103e-16 | 1.124e-16 | 1.082e-16 | 4.917e-17 |
| Poisson 3D | Math CG | 15 / 15 / 0 / 6 | 9.938e-7 | 6.653e-9 | 5.811e-9 | 1.938e-16 | 3.372e-17 |
| Poisson 3D | Math PCG | 15 / 15 / 0 / 6 | 9.938e-7 | 6.653e-9 | 5.811e-9 | 5.024e-16 | 1.210e-16 |
| Poisson 3D | Physics CG | 15 / 15 / 0 / 6 | 9.938e-7 | 6.653e-9 | 5.811e-9 | 1.580e-16 | 9.795e-17 |
| Poisson 3D | Physics PCG | 15 / 15 / 0 / 6 | 9.938e-7 | 6.653e-9 | 5.811e-9 | 3.229e-17 | 1.080e-17 |
| seeded Gram + shift | Math CG | 6 / 6 / 0 / 6 | 7.365e-12 | 1.054e-14 | 9.392e-15 | 1.292e-13 | 2.108e-15 |
| seeded Gram + shift | Math PCG | 6 / 6 / 0 / 6 | 8.581e-12 | 1.228e-14 | 1.449e-14 | 2.679e-13 | 3.570e-15 |
| seeded Gram + shift | Physics CG | 6 / 6 / 0 / 6 | 9.029e-11 | 1.292e-13 | 1.182e-13 | 9.326e-13 | 1.163e-14 |
| seeded Gram + shift | Physics PCG | 6 / 6 / 0 / 6 | 3.581e-11 | 5.123e-14 | 4.703e-14 | 3.322e-13 | 4.606e-15 |

- Physics Jacobi 単独の参考結果は対角系・ゼロ初期値で `Converged`、反復 1、真残差 L2 と相対解誤差はともに 0。
- 条件数 1e8 の対角系に反復予算1を与えた。Math / Physics の CG はともに `IterationLimit`、真残差 L2 は約 9.999e3、相対残差は約 9.999e-5、相対解誤差は約 8.165e-1。両 PCG はともに1反復で `Converged`、各誤差は 0。対角前処理がこの行列の逆作用と一致するケース。
- 通常ケースでの差には、Physics が反復ごとに真残差を評価し、Math が漸化式で残差を更新して収束候補時・終了時に再評価する違いがある。反復数・残差値の一致は合格条件に含めていない。

### 実行範囲

- `scripts/test-windows-math.ps1 -Configuration Debug/Release` の登録コマンドを Phase 3 と追加比較まで実行した。両構成で終了コード0、コンパイラ警告0件。CSV00 fixture 検証と Math Expansion Phase 1–3 を含み、Math float CG / PCG は既存 Phase 3 で別途通過した。後続の Math / Geometry スイートとベンチマークの再実行は今回の検証範囲外。
- Physics の `Root.exe --test-linear-solver` は CSV00 と同一の製品ソースでビルド済みの Debug / Release を再利用し、両構成で終了コード0。CSV01 の比較実行ファイルには Physics のソルバー実装をリンクした。
- 詳細ログは `artifacts/csv01/{Debug,Release}/{build,tests}.log`。
- 次の CSV02 で失敗時の終了状態、残差、解の更新契約を確認する。

## CSV02 — 残差・停止・失敗契約

基準 `d98bfd6bf61df889c426a3b644ba3f381a396d20`（CSV01 マージ後の `master`）。以下は期待値と MSVC x64 Debug／Release の観測結果。すべての試行で RHS の保持と、状況に応じた解の保持または更新を終了状態・残差と別に照合した。

### 終了状態と残差の読み方

| Math | Physics | 条件と残差 |
|---|---|---|
| `Converged` | `Converged` | 停止条件を満たした。Math は非ゼロ RHS で相対、ゼロ RHS で絶対 L2。Physics は絶対 L2 |
| `IterationLimit` | `IterationLimit` | 反復予算を使い切った。残差は返した解について有効 |
| `InvalidInput` | `InvalidInput` | 初期検証で拒否。Math の `+Inf` と Physics の既定値 `0` はどちらも残差未計測。Physics の `0` は収束の根拠に使えない |
| `Breakdown` | `Breakdown` | 曲率などの数値異常。Physics は検証済み残差があれば保持する。初回計測に失敗した場合などは NaN／Inf |
| `OperatorFailure` | `Breakdown` | `Apply` 失敗。Math の残差は `+Inf`。Physics は失敗箇所に応じ未計測の NaN または直前の検証済み残差 |
| `PreconditionerFailure` | `Breakdown` | Math は callable の失敗を通知する。Physics PCG は外部 callable を受け取らず、対角取得・内蔵前処理の異常を `Breakdown` で返す |
| 該当なし | `RequiresPositiveDefinite` | Physics の SPD 宣言による事前拒否。残差は NaN。Math CG の SPD は呼び出し側の前提 |

### 入力と停止

| ケース | Math の期待・実測 | Physics の期待・実測 |
|---|---|---|
| 空系 | 空の入力で `Converged`、0反復、残差0 | `InvalidInput`、0反復、残差未計測 |
| RHS／解の次元不一致、完全・部分 alias、RHS／初期解の NaN／Inf | `InvalidInput`、`Apply` なし、入力保持 | 同じ。残差値は既定の0 |
| 負／非有限 tolerance | `InvalidInput`、入力保持 | 同じ |
| tolerance 0／相対 tolerance 1 | 0 は拒否。1 は受理し、初期相対残差1で0反復収束 | 両 tolerance 0 は受理して厳密残差0で1反復収束。相対1は拒否 |
| ゼロ RHS（非ゼロ初期解）／初期収束 | 解をゼロに更新して1反復／既知解保持で0反復 | 同じ。絶対許容値を設定 |
| 反復予算0 | `IterationLimit`、0反復、相対残差1（終了時再測定あり） | `IterationLimit`、0反復、絶対残差2 |
| SPD 宣言なし、実際に負曲率 | `Breakdown`、初期解保持、相対残差1 | `RequiresPositiveDefinite`、`Apply` なし。宣言を true にした負曲率ケースは `Breakdown`、絶対残差1 |
| 対角が 0／負／NaN／Inf | `MatrixFreeJacobi::FromDiagonal` が構築を拒否 | PCG が `Breakdown`、0反復、NaN。対角取得が false を返すケースも同じ |

### 呼び出し番号で注入した失敗

| 注入箇所 | Math の期待・実測 | Physics の期待・実測 |
|---|---|---|
| `Apply` 初回で false | `OperatorFailure`、初期解、残差 `+Inf` | `Breakdown`、初期解、残差 NaN |
| `Apply` 2回目（探索方向）で false／NaN | `OperatorFailure`、初期解、残差 `+Inf` | `Breakdown`、初期解、検証済み絶対残差1 |
| `Apply` 3回目（Math の収束候補確認、Physics の候補解計測）で false | `OperatorFailure`、有限解を公開済み、1反復、残差 `+Inf` | `Breakdown`、失敗した候補解を公開せず0反復、絶対残差1 |
| 予算1で `Apply` 3回目に false（Math の上限到達時再測定、Physics の候補解計測） | `IterationLimit` 候補が `OperatorFailure` に更新、1反復、残差 `+Inf` | `Breakdown`、0反復、初期解と絶対残差 √2 |
| 第2探索方向で false（Math 3回目、Physics 4回目） | `OperatorFailure`、最初の有限解を保持、1反復、残差 `+Inf` | `Breakdown`、最初の検証済み解と絶対残差を保持、1反復 |
| 前処理 callable 1回目で false／NaN | `PreconditionerFailure`、0反復、再測定した相対残差1。続く `Apply` 2回目も失敗すると `OperatorFailure` と `+Inf` | 対応する外部 callable なし |
| 前処理 callable 2回目で false | `PreconditionerFailure`、最初の有限解を保持、1反復、再測定した相対残差1/3 | 対応する外部 callable なし |

有限解と検証済み解を公開する時点の違い、空系・許容値の受理範囲、終了状態の粒度は API ごとの観測された契約差。Math の二重失敗では先行する前処理失敗の情報が失われることを再現した。診断情報の優先順位を変更するかは保留。Physics の `InvalidInput` で既定値0が返る事実も再現した。終了状態と残差の有効性を併せて扱う必要があり、既存 API の数値挙動は今回変更していない。

### 検証

- `scripts/test-windows-math.ps1` の Debug／Release 登録コマンドを Phase 3 と比較テストまで実行。CSV02 はソルバー実行60件と Jacobi 構築拒否4件、CSV01 は117件、CSV00 は fixture 7件。既存 Math Expansion Phase 1–3（float 回帰を含む）も両構成で通過。終了コード0、コンパイラ警告0件。
- 実行ログは `artifacts/csv02/{Debug,Release}/{build,tests}.log`。製品ターゲットと後続のベンチマークは今回の検証範囲外。
- 次の CSV03 では、現行の残差評価契約のまま `Apply` と前処理等の呼び出し回数を計測する。

## CSV03 — Operator 呼び出しと実行時間

基準 `16f4c8f680f3c7abc81fa9759d54a9a682eb1e49`（CSV02 マージ後の `master`）。Windows x64、Intel Core i9-10900K、MSVC 19.51.36260.0。MSVC の同じ Release フラグ（`/O2 /DNDEBUG`）で Math／Physics の4経路を実行した。

### 条件と測り方

- 1D 三重対角（tri）と2D 格子（grid）で同次 Dirichlet の離散 Laplacian に正の交互対角シフト1／2を加えた。サイズは64、512、4096、32768。格子は順に8×8、16×32、64×64、128×256。右辺は決定的な既知解から生成し、初期解は全成分0、相対許容値は `1e-8`、反復上限は各128。
- 時間予算は全ケース120秒で各 solve 後に確認する。未知数上限32768、フルサイズ配列24本を見込んだ double 配列の予算32 MiB を事前設定した。これは容量見積もりであり、実割当の計測は CSV04 で行う。
- 計数は問題・解法ごとに1回。時刻計測はカウンタのない同じ演算子でウォームアップ1回以上の後、開始順を交代させながら11回。区間は solve とそこで行う前処理の準備を含む。右辺生成、解の初期化、独立残差評価は区間外。Physics の workspace は解法ごとに再利用した。
- Apply は初回1回、探索方向1回／完了反復、残りを真残差再測定とした。表の「再測定」は初回を除く。Math の再測定は最大1回で、今回の成功経路では再始動は観測されなかった。Physics は候補解ごとに再測定した。検証用 Apply は計数と時間測定の外。計装できる Jacobi 呼び出しは実測し、Physics PCG の内部 Jacobi（†）は成功反復数から導出した。Math CG 内部の恒等前処理も反復ごとに1回で、表の Jacobi 件数には含めていない。
- 基準実装の残差評価頻度で測定した。同じ頻度に変更した実験や性能の優劣判定は今回の計測範囲外。

再現コマンド

```powershell
./scripts/test-windows-math.ps1 -Configuration Debug -LinearSolverBenchmark
./scripts/test-windows-math.ps1 -Configuration Release -LinearSolverBenchmark
```

### Release の実測

全32経路が収束。失敗 Apply は全行0、独立相対残差の最大は `9.982544e-9`。時間はミリ秒の中央値と最小–最大。

| 問題 | n | 解法 | 反復 | Apply | Apply／反復 | 再測定 | GetDiagonal | Jacobi | 真相対残差 | 中央値 ms | 最小–最大 ms |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| tri | 64 | Math CG | 15 | 17 | 1.133 | 1 | 0 | 0 | 6.252956e-09 | 0.01770 | 0.01760–0.01850 |
| tri | 64 | Physics CG | 15 | 31 | 2.067 | 15 | 0 | 0 | 6.252956e-09 | 0.01070 | 0.01050–0.01090 |
| tri | 64 | Math PCG | 15 | 17 | 1.133 | 1 | 1 | 15 | 4.860953e-09 | 0.01760 | 0.01750–0.01860 |
| tri | 64 | Physics PCG | 15 | 31 | 2.067 | 15 | 1 | 15† | 4.860953e-09 | 0.01060 | 0.01040–0.01080 |
| grid | 64 | Math CG | 17 | 19 | 1.118 | 1 | 0 | 0 | 8.770453e-09 | 0.02690 | 0.02660–0.03510 |
| grid | 64 | Physics CG | 17 | 35 | 2.059 | 17 | 0 | 0 | 8.770453e-09 | 0.02480 | 0.02470–0.02500 |
| grid | 64 | Math PCG | 17 | 19 | 1.118 | 1 | 1 | 17 | 6.314508e-09 | 0.02750 | 0.02700–0.02790 |
| grid | 64 | Physics PCG | 17 | 35 | 2.059 | 17 | 1 | 17† | 6.314508e-09 | 0.02500 | 0.02450–0.02520 |
| tri | 512 | Math CG | 14 | 16 | 1.143 | 1 | 0 | 0 | 9.458333e-09 | 0.12770 | 0.12690–0.13260 |
| tri | 512 | Physics CG | 14 | 29 | 2.071 | 14 | 0 | 0 | 9.458333e-09 | 0.07550 | 0.07120–0.07710 |
| tri | 512 | Math PCG | 14 | 16 | 1.143 | 1 | 1 | 14 | 5.877290e-09 | 0.12670 | 0.12470–0.13580 |
| tri | 512 | Physics PCG | 14 | 29 | 2.071 | 14 | 1 | 14† | 5.877290e-09 | 0.07320 | 0.07230–0.07530 |
| grid | 512 | Math CG | 21 | 23 | 1.095 | 1 | 0 | 0 | 4.858719e-09 | 0.25220 | 0.24580–0.27910 |
| grid | 512 | Physics CG | 21 | 43 | 2.048 | 21 | 0 | 0 | 4.858719e-09 | 0.23380 | 0.22320–0.23710 |
| grid | 512 | Math PCG | 19 | 21 | 1.105 | 1 | 1 | 19 | 9.282433e-09 | 0.22840 | 0.22080–0.23000 |
| grid | 512 | Physics PCG | 19 | 39 | 2.053 | 19 | 1 | 19† | 9.282433e-09 | 0.21450 | 0.20450–0.21790 |
| tri | 4096 | Math CG | 13 | 15 | 1.154 | 1 | 0 | 0 | 8.587015e-09 | 0.97990 | 0.97260–1.00480 |
| tri | 4096 | Physics CG | 13 | 27 | 2.077 | 13 | 0 | 0 | 8.587015e-09 | 0.56930 | 0.54240–0.57580 |
| tri | 4096 | Math PCG | 13 | 15 | 1.154 | 1 | 1 | 13 | 6.996287e-09 | 0.99150 | 0.98180–1.00080 |
| tri | 4096 | Physics PCG | 13 | 27 | 2.077 | 13 | 1 | 13† | 6.996287e-09 | 0.55300 | 0.53900–0.57840 |
| grid | 4096 | Math CG | 20 | 22 | 1.100 | 1 | 0 | 0 | 9.982544e-09 | 1.93800 | 1.92050–1.96360 |
| grid | 4096 | Physics CG | 20 | 41 | 2.050 | 20 | 0 | 0 | 9.982544e-09 | 1.80150 | 1.79170–1.80630 |
| grid | 4096 | Math PCG | 19 | 21 | 1.105 | 1 | 1 | 19 | 6.831365e-09 | 1.89650 | 1.88820–1.91630 |
| grid | 4096 | Physics PCG | 19 | 39 | 2.053 | 19 | 1 | 19† | 6.831365e-09 | 1.73070 | 1.65850–1.74830 |
| tri | 32768 | Math CG | 13 | 15 | 1.154 | 1 | 0 | 0 | 3.048657e-09 | 8.02370 | 7.97290–8.09390 |
| tri | 32768 | Physics CG | 13 | 27 | 2.077 | 13 | 0 | 0 | 3.048657e-09 | 5.53370 | 5.51460–5.57070 |
| tri | 32768 | Math PCG | 13 | 15 | 1.154 | 1 | 1 | 13 | 2.497652e-09 | 8.06540 | 8.03840–8.28870 |
| tri | 32768 | Physics PCG | 13 | 27 | 2.077 | 13 | 1 | 13† | 2.497652e-09 | 4.50620 | 4.45020–4.53490 |
| grid | 32768 | Math CG | 20 | 22 | 1.100 | 1 | 0 | 0 | 7.283100e-09 | 15.65110 | 15.57780–15.74030 |
| grid | 32768 | Physics CG | 20 | 41 | 2.050 | 20 | 0 | 0 | 7.283100e-09 | 14.60240 | 14.53790–14.68350 |
| grid | 32768 | Math PCG | 19 | 21 | 1.105 | 1 | 1 | 19 | 6.121074e-09 | 15.39970 | 15.28980–15.46940 |
| grid | 32768 | Physics PCG | 19 | 39 | 2.053 | 19 | 1 | 19† | 6.121074e-09 | 14.39130 | 14.33600–14.51700 |

### 検証

- Debug／Release とも4解法の計数検証に成功。1反復収束時は Apply 3回、探索方向での失敗注入時は Apply 2回のうち1回が失敗。Jacobi 対角取得と Math PCG の前処理呼び出し件数も照合した。
- Release の時間測定では全サンプルで計数時と同じ反復数で収束し、各サンプルで真残差を検証した。単一サンプル最大 `15.74030 ms`。
- CSV00–02、既存 Math Expansion Phase 1–3 は Debug／Release で再実行。製品ソースと既存ベンチマークに変更はなく、Raven 本体と後続の Math／Geometry スイートは再実行していない。
- ログは `artifacts/math/linear-solver/{Debug,Release}/{build,tests}.log` と `artifacts/csv03/{Debug,Release}/{build,tests}.log`。次の CSV04 で cold／warm／resize の workspace と実割当を比較する。
