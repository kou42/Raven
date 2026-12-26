# Implementation Progress

基準: 0ff34ce68a266702b70ab58db92e53c9c656e2a1
基準時点の棚卸しと、設計修正 Phase ごとの検証結果を記録する。

## ステータス
NOT_STARTED / IN_PROGRESS / IMPLEMENTED（検証未完了） / VERIFIED（実装・検証完了） / BLOCKED / DEFERRED。
設計修正Phaseの進捗は既存機能の有無と区別する。

| Phase | 状態 |
|---|---|
| 0 | VERIFIED（[基準計測](PhysicsNumericalArchitecturePhase0Baseline.md)・PR #445） |
| 1 | VERIFIED |
| 2 | VERIFIED |
| 3 | VERIFIED |
| 4 | VERIFIED |
| 5 | VERIFIED |
| 6 | VERIFIED |
| 7 | VERIFIED |
| 8 | VERIFIED |
| 9 | VERIFIED |
| 10 | VERIFIED |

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

## Phase 4 の検証記録

- 基準は Phase 3 を取り込んだ `0a6365f4`。補間、格子サンプリング、Semi-Lagrangian、Upwind と保存型面流束の契約を記録した。[数値層の補間と輸送](../Architecture/NumericalArchitecture.md#phase-4-の補間と輸送)
- Visual Studio 18 Community で Debug x64 と Release x64 はともに終了コード 0。ビルドスクリプトの警告報告値は Debug 40件、Release 20件。
- Debug の `--test-numerical-grid`、`--test-grid-differential`、`--test-mac-fluid`、`--test-thermal-grid`、`--test-adaptive-grid` はすべて終了コード 0。
- 補間は線形・双線形・三線形の期待値と一致した。面配置かつ stride 付きのサンプルで周期端と重複面、端点クランプ、単一セル軸、不正座標を確認。周期 MAC の半セル・1セル移流は期待値と完全一致し、非有限の出発点は拒否した。
- 熱収支誤差は 0 J、移流熱量は 25 J。断熱拡散の収束比は 3.94104。流出係数が1ちょうどの正逆両方向で収支が保存され、直上または非有限入力では増減量を返さなかった。熱連成の状態保持も回帰で確認した。
- `structure.txt` は Raven の1,181ファイル・123ディレクトリに一致。新規6ファイルを Visual Studio に登録。数値層から到達する45ファイルで循環 include と Scene・個別 Domain への逆依存は0件。

## Phase 5 の検証記録

- 基準は Phase 4 を取り込んだ `db15510d`。互換 `Solve` と `SolveStatic` は同じ反復処理を使う。[線形ソルバーの契約](../Architecture/NumericalArchitecture.md#phase-5-の線形ソルバー)
- Visual Studio 18 Community の Debug x64、Release x64 はともに終了コード 0。ビルドスクリプト報告の警告は Debug 40件、Release 20件。
- Debug の `--test-linear-solver`、`--test-multigrid`、`--test-electromagnetism`、`--test-mac-fluid` はすべて合格。Jacobi・CG・PCG の両経路の結果、非 SPD の拒否、対角の検証、純 Neumann の適合条件と基準値、反復上限、2反復目失敗時の最後の解の保持を確認した。
- Multigrid は重み付き Jacobi の交互符号誤差の減衰、奇数個の細セルを含む `Pᵀ` と `P` の内積一致、粗格子補正の加算を個別に確認した。
- `structure.txt` は Raven の1,187ファイル・123ディレクトリと一致。新規6ファイルを Visual Studio に登録。数値層から到達する51ファイルに循環 include と Scene・個別 Domain への逆依存は0件。

`Root/Root` から `../x64/Release/Root.exe --benchmark-linear-dispatch` を実行する。可変係数の Poisson 問題に対し、初期値ゼロ、PCG、相対 L2 許容値 1e-9、上限2,000反復を共通にする。Workspace は経路ごとに再利用し、両経路の順序を交互にして1回のウォームアップ後の3回の中央値を取る。最大誤差の許容値は 1e-6。

| 格子 | 互換 (ms) | 静的 (ms) | 反復数 | L2 残差 | 製造解との最大絶対誤差 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 8³ | 1.4710 | 1.4761 | 44 | 3.27381416e-07 | 4.57338056e-10 |
| 32³ | 443.1004 | 443.1357 | 189 | 4.63884612e-06 | 2.32145303e-10 |

反復数、残差、最大誤差は両経路の報告値が一致。時間は求解全体を計測した値で、両サイズとも差は1%未満だった。既存の MAC と静電の呼び出しは互換入口を使用する。

## Phase 6 の検証記録

- 基準は Phase 5 を取り込んだ `726b2692`。Serial、SSE2、Jobs の内積と CG / PCG の曲率への適用方法を記録した。[CPU 内積の契約](../Architecture/ExecutionBackend.md#phase-6-の-cpu-内積)
- Visual Studio 18 Community の Debug x64 と Release x64 は終了コード0。ビルドスクリプトの警告報告値は40件・20件。Debug の `--test-cpu-execution`、`--test-linear-solver`、`--test-multigrid`、`--test-electromagnetism`、`--test-mac-fluid` は全件合格。
- 非整列バッファ、空入力、長さ不一致、SIMD 端数、不均等な Jobs 分割、Workspace 再利用、プール未指定時の逐次実行を確認した。可変係数 Poisson の PCG では全経路が同じ残差・解誤差の許容条件を満たし、Serial 解との最大差は 1e-8 以下だった。
- 新規2ファイルを Visual Studio に登録。`structure.txt` は1,189ファイル・124ディレクトリと一致。Numerical から到達する54ファイルに include の循環と Scene・個別 Domain への逆依存は0件。

`Root/Root` から `../x64/Release/Root.exe --benchmark-cpu-execution` を実行。4ワーカーのプールを再利用し、1回のウォームアップ後の9回の中央値を取った。すべてのサイズで内積は一致した。

| 要素数 | Serial (µs) | SIMD (µs) | Jobs (µs) |
| ---: | ---: | ---: | ---: |
| 4 | 計時分解能未満 | 計時分解能未満 | 7.1 |
| 1,024 | 0.8 | 0.4 | 3.2 |
| 65,536 | 53.6 | 27.0 | 25.3 |
| 1,048,576 | 945.1 | 594.4 | 305.6 |

4要素の Jobs は1要素ずつ4件に分けるため、投入・待機・縮約を含む固定費の目安になる。計測にはワーカープールの生成と入力バッファの確保を含まない。値は内積単体の実測で、ソルバー全体への効果は未計測。

## Phase 7 の検証記録

- 基準は Phase 6 を取り込んだ `28c79f06`。GPU Poisson の準備済みリソースと記録状態を整理し、準備失敗時の再試行、部分記録失敗時の結果非公開を検証した。[GPU Poisson 実行契約](../Architecture/ExecutionBackend.md#phase-7-の-gpu-poisson-実行契約)
- Visual Studio 18 Community の Debug x64 アプリと Release x64 GPU 統合テスト用ターゲットはともに終了コード0。警告はビルドスクリプトの報告値で40件・20件。Debug の線形ソルバー／Poisson と Multigrid が合格した。
- OpenGL、Vulkan、DirectX 12 で各2ケース合格。失敗注入で一時バッファの解放、別 Encoder の拒否、部分記録後の再試行拒否を確認。実 GPU で二重記録を拒否し、各ケース259 dispatch・259 Storage barrier、記録中の readback は0回だった。
- `structure.txt` は Raven の1,189ファイル・124ディレクトリと一致。include の循環と Scene・個別 Domain への逆依存は0件。

Release の `RavenUIGPUTests.exe --poisson=<opengl|vulkan|dx12>` を `Root/Root` から実行した。Vulkan と DirectX 12 用バイナリは Phase 0 と同じ `glslc` と `dxc -T cs_6_0 -E CSMain` で生成した。[Phase 0 の検証手順](PhysicsNumericalArchitecturePhase0Baseline.md)

同じ Poisson 系で解の最大絶対差 < 2e-4、最大絶対残差 < 5e-4 を共通の合格条件とした。参照は解析解に1e-9以内の FP64 解。CPU PCG は絶対 L2 停止閾値 4.95e-4 を使い、105セル・4セルでそれぞれ14・3反復、最終 L2 残差は 4.98394e-13・2.08119e-14。CPU 解は参照解と一致した。GPU の残差を CPU で再計算し、GPU 上の縮約結果と照合した。

| RHI | セル数 | GPU 反復 | GPU 最大解差 | GPU 最大残差 | CPU で再計算した GPU 最大残差 | GPU (ms) | CPU (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| opengl | 105 | 256 | 5.24521e-06 | 9.34601e-05 | 9.32217e-05 | 2.48832 | 0.0966 |
| opengl | 4 | 257 | 7.15256e-07 | 2.86102e-06 | 2.86102e-06 | 1.62714 | 0.0008 |
| vulkan | 105 | 256 | 5.00679e-06 | 8.96454e-05 | 8.96454e-05 | 0.430176 | 0.0967 |
| vulkan | 4 | 257 | 7.15256e-07 | 2.86102e-06 | 2.86102e-06 | 0.381984 | 0.0007 |
| dx12 | 105 | 256 | 5.00679e-06 | 8.96454e-05 | 8.96454e-05 | 0.98816 | 0.0972 |
| dx12 | 4 | 257 | 7.15256e-07 | 2.86102e-06 | 2.86102e-06 | 0.941056 | 0.0011 |

CPU は Workspace を再利用し、1回のウォームアップ後の5回の求解時間の中央値。GPU は記録したステンシルと縮約のタイムスタンプ1回分で、準備や readback は区間外。105セルは Upload 6,736 B、Readback 424 B、論理バッファ 7,620 B。4セルはそれぞれ272 B、20 B、324 B。転送量と容量は全 RHI で一致し、readback は各ケース2回。実 VRAM とエンドツーエンド時間は未計測。

## Phase 8 の検証記録

- 基準は Phase 7 を取り込んだ `9423d886`。熱場のセル参照を数値格子の座標変換と配置に接続した。MAC の圧力射影と、静電・定常電流の自由セルを静的 PCG に移行した。[Domain 統合の契約](../Architecture/PhysicsArchitecture.md#phase-8-の-domain-統合)
- Visual Studio 18 Community の Debug x64・Release x64 は終了コード0。ビルドスクリプトの警告報告値は40件・20件。
- Debug の `--test-thermal-grid`、`--test-mac-fluid`、`--test-electromagnetism`、`--test-yee-fdtd`、`--test-scene-simulation PhysicsSimulationWorld`、`--test-scene-fluid`、`--test-gpu-sdf-fluid` は7件すべて合格。
- 熱場は内部境界と上端、直前のサンプル、非有限座標、旧来の格子へのフォールバックを確認した。境界上の粒子熱源は温度評価と同じセルに入り、入力2 Jに対して格子全体の内部エネルギーが2 J増加した。
- CPU の熱連成ケースで熱収支誤差0 J、移流熱量25 J。GPU 格子流体の熱連成では第2ステップで完了済みの速度第1世代を使い、熱収支誤差0 J、下流温度20 K。完了世代が未公開の間は温度を保持した。
- 静電の電荷収支誤差は 5.32907052e-15 C、定常電流の収支誤差は 6.21724894e-15 A。Yee の 8×6×4 周期ケースの相対エネルギー誤差は 3.44169138e-15。MAC 圧力射影、World の連成と Scene Fluid の回帰も合格した。
- `structure.txt` は1,189ファイル・124ディレクトリに一致。Numerical の include に循環と Scene・個別 Domain への逆依存は0件。

## Phase 9 の検証記録

### 動的 Sparse タイルの追加・削除

- 基準は Phase 8 を取り込んだ `8190b006`。追加は末尾へゼロ初期化し、削除は既存タイルの相対順を維持する。範囲外と重複操作を拒否し、追加・削除後は active の参照と出力件数を取り直す。[動的タイルの契約](../Architecture/GridStoragePolicy.md#phase-9-の動的タイル)
- Debug x64 と Release x64 のビルドに成功した。初回は1要素のテスト用配列の型推論を修正する必要があり、差分ビルドの最終結果は終了コード0、警告は Debug 2件、Release 0件。
- Debug の `--test-adaptive-grid` と `--test-grid-differential` が合格した。無効操作時の保持、先頭削除後の索引、空集合、再追加時のゼロ初期化、削除後の halo、同一ゼロ背景での Dense／Sparse 一致を確認。固定 1D AMR は粗・細の最大誤差 0.00103309526 → 0.000264828071、質量ドリフト0。
- `structure.txt` の1,189ファイル・124ディレクトリとソース構成が一致し、数値層の循環 include と Scene・個別 Domain への逆依存は0件。

Release の `--benchmark-sparse-tiles` は固定集合の96³格子で、全3ケースの Dense／Sparse 出力が一致した。計測はタイル集合確定後の Apply 区間の中央値（1回ウォームアップ、5回測定）。

| Active / 全タイル | Dense Apply (ms) | Sparse Apply (ms) |
| ---: | ---: | ---: |
| 27 / 1,728 | 1.1898 | 0.0635 |
| 216 / 1,728 | 1.1892 | 0.5307 |
| 1,728 / 1,728 | 1.2053 | 7.9032 |

集合の追加・削除に掛かる時間は未計測。Phase 9 の残りの作業はロードマップを参照。

### Sparse タイルのプール化と索引

- 基準は PR #454 を取り込んだ `309b736f`。タイル本体を再利用できるスロットに格納し、`FlatHashMap` で active 座標からスロットを引く。出力順、ゼロ初期化、面 halo の契約を維持した。
- Visual Studio 18 Community の Debug・Release x64 ビルドはいずれも終了コード0。警告はビルドスクリプト報告値で Debug 40件、Release 20件。
- `--test-adaptive-grid` と `--test-grid-differential` が合格。各辺100万セルの格子で2タイルの索引、32回の空きスロット再利用、コピーと移動、既存の Dense／Sparse 比較と AMR 回帰を確認した。`structure.txt` は追跡対象の1,189ファイルと一致。

Release の `--benchmark-sparse-tiles` は 96³ 格子で全3ケースの Dense／Sparse 出力が一致。Apply は1回のウォームアップ後、5回の中央値。追加と削除は先頭削除・末尾再追加を交互に64回行ったときの各中央値。

| Active / 全タイル | Dense Apply (ms) | Sparse Apply (ms) | 索引 (B) | タイルプール (B) | 削除 (µs) | 追加 (µs) |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 27 / 1,728 | 1.1793 | 0.0597 | 1,536 | 216,000 | 0.1 | 0.1 |
| 216 / 1,728 | 1.1664 | 0.5740 | 12,288 | 1,728,000 | 0.1 | 0.2 |
| 1,728 / 1,728 | 1.2273 | 8.0318 | 98,304 | 13,824,000 | 0.4 | 0.3 |

旧実装の密な索引は同じ格子で占有率を問わず13,824 B（x64）。疎なケースでは索引容量が減り、全占有では増えた。上表は論理容量で、アロケータの管理オーバーヘッドを含むプロセス使用量は未計測。

### Sparse の面 halo 差分更新

- 基準は PR #455 を取り込んだ `4815f997`。境界セルの書き込みを受ける側の面を記録し、タイル集合の変更後は全アクティブ面を取り直す。
- Visual Studio 18 Community の Debug・Release x64 ビルドはいずれも終了コード0。ビルドスクリプト報告の警告は Debug 40件、Release 20件。
- Debug の `--test-adaptive-grid` と `--test-grid-differential` は合格。変更なしの再適用、3軸の正負方向、角からの複数面更新、タイル内部への書き込み後に Dense と Sparse の全出力を比較した。集合変更とスロット再利用は既存の回帰で確認した。

Release の `--benchmark-sparse-tiles` は、既存の3占有率ケースすべてで Dense と Sparse の出力が一致した。面更新の比較は 96³ セル、全1,728タイルをアクティブにし、1回のウォームアップ後に5回測定した中央値。計測範囲は halo 更新を含む `ApplyLaplacian` 全体。

| 条件 | Apply (ms) |
| --- | ---: |
| 初回 | 7.7118 |
| 変更なしで再適用 | 1.5996 |
| 境界セル1個の変更後 | 1.6257 |

面コピー単体の時間は未計測。部分更新時はアクティブスロットの面フラグを走査する。

### Sparse の勾配・発散

- 基準は PR #456 を取り込んだ `8b18f72e`。勾配は既存の面 halo と Dense の内部面ステンシルを再利用する。発散はアクティブタイル順に与えられた面値を各セルで差分する。
- Debug・Release x64 のビルドは成功。警告はビルドスクリプト報告で Debug 40 件、Release 20 件。
- `--test-grid-differential` と `--test-adaptive-grid` は合格。3軸の異なるセル幅、共有面、inactive と領域外、境界セル変更、タイル追加・削除について Dense と一致した。発散の体積積分と境界の正味流束の一致、および不正な入力で出力が保持されることも確認した。
- Release の `--benchmark-sparse-tiles` は既存の3占有率ケースで Dense と Sparse の Laplacian 出力が一致した。追加した勾配・発散単体の性能は未計測。

### Sparse のスカラー移流

- 基準は PR #457 を取り込んだ `7f039f42`。MAC 面速度のセル中心平均で出発点を計算し、既存の三線形補間でアクティブセルへ結果を返す。失敗時は出力全体を保持する。
- Debug・Release x64 のインクリメンタルビルド成功。ビルドスクリプト報告の警告は Debug 2件、Release 0件。
- `--test-adaptive-grid`、`--test-numerical-grid`、`--test-mac-fluid` は合格。ゼロ時間刻み、3軸の異なるセル幅、正負の斜め移流、離れたタイル、領域外、タイル削除・再追加を Dense と比較した。不正な入力件数・セル幅・時間刻みや、最後のセルで出発点の計算が失敗する場合の出力保持も確認した。
- Release の `--benchmark-sparse-tiles` は既存の3占有率で Laplacian の Dense と Sparse が一致。96³セル・全1,728タイルの移流は、1回のウォームアップ後に5回測定した中央値が 203.9412 ms。一時バッファの確保と出力へのコピーを含む。Dense の移流時間は未計測。

### Sparse の Poisson 求解

- 基準は PR #458 を取り込んだ `2c29619e`。ゼロ背景を固定した定係数の負の Laplacian を、既存の Jacobi 前処理付き CG で解く。アクティブ順と隣接オフセットを生成時に確定する。
- Debug・Release x64 ビルド成功。ビルドスクリプト報告の警告は Debug 40件、Release 20件。
- `--test-linear-solver`、`--test-adaptive-grid`、`--test-multigrid` は合格。異なるセル幅での Dense 参照比較、正の対角成分と対称性、既知解と実残差、作成後のタイル削除・再追加を確認した。
- Release の `--benchmark-sparse-tiles` は既存の3占有率で Laplacian の Dense と Sparse が一致した。Poisson は 96³ セル中 216 アクティブタイル（110,592 未知数）で、ゼロ初期値から 47 反復、相対実残差 7.68478602e-9。ウォームアップ1回の後に5回測定した求解時間の中央値は 96.4783 ms。演算子生成・右辺準備・初期化は計測区間の外。Dense の求解時間は未計測。

### Sparse の GPU リソース

- 基準は PR #459 を取り込んだ `98e29cf0`。アクティブ順の XYZ タイル座標と FP32 内部セル値を別バッファに転送する。論理転送量は1タイル当たり 2,060 B。
- Debug・Release x64 ビルド成功。ビルドスクリプト報告の警告は Debug 40件、Release 20件。Release の GPU 統合テストもビルド成功（警告0件）。`--test-adaptive-grid` は合格。
- `RavenUIGPUTests.exe --sparse-grid-resources=<opengl|vulkan|dx12>` で、2タイルから1タイルへ削除し、再追加して順序が変わった結果を読み戻した。座標・FP32 値が全バイト一致し、GPU リソースの呼び出し元の参照を解放した後もチケットから読み戻せた。
- 容量超過と FP32 範囲外は転送前に拒否し、2本目の確保に失敗した場合は1本目を解放して再試行できることを失敗注入で確認した。各バックエンドで upload・readback はそれぞれ1タイルで 2,060 B、2タイルで 4,120 B。DX12 のテストは既存の Reduction シェーダー（DXIL）を入力の初回使用に利用した。実 VRAM 使用量は未計測。

### Sparse の Fluid 統合

- 基準は PR #460 を取り込んだ `5fd1a9b1`。CPU の Sparse MAC 圧力投影を追加し、補正後の面速度を既存のスカラー移流に渡した。
- Debug・Release x64 ビルド成功。ビルドスクリプト報告の警告は Debug 40件、Release 20件。
- `--test-mac-fluid`、`--test-adaptive-grid`、`--test-grid-differential`、`--test-linear-solver` は合格。圧力と面速度は既知解と一致し、不正な面値・件数、共有面の不一致、反復上限到達を拒否した。
- 発散の L2 ノルムは初回4タイルで 419.908026 → 3.71119479e-9、削除後3タイルで 432.657702 → 2.90132303e-9、再追加後4タイルで 419.908026 → 3.71119054e-9。境界は欠損タイルと領域外で圧力インパルスをゼロとした。投影の処理時間は未計測。

### AMR 1D 回帰

- 基準は PR #461 を取り込んだ `2f6fabee`。固定 2:1 パッチの左端・内部・右端で、積分流束の符号、両側の収支、被覆粗セルの平均への同期、セル幅で重み付けした総量を確認した。
- 不安定な時間刻み、範囲外のパッチ、奇数個の細セルを拒否し、粗・細の両格子を保持した。実行時の演算実装は変更していない。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。ビルドスクリプト報告の警告は Debug 40件、Release 20件。
- 両構成で解析セル平均に対する AMR 最大絶対誤差は粗格子16セルで 0.00103309526、32セルで 0.000264828071。32セルケースと同じ細幅の一様格子では 0.0000077385386。AMR の総量ドリフトは両解像度で計測上 0。時間とメモリの比較は未計測。

### AMR の Patch・Transfer 分離

- 基準は PR #462 を取り込んだ `0a661c32`。固定 2:1 の被覆範囲と格納領域の検証を `AMRPatch` に分離した。補間・平均化は `AMRTransfer` にまとめ、拡散の既存入口と保存型流束を維持した。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。ビルドスクリプト報告の警告は Debug 40件、Release 20件。線形場の再現、補間から平均化への往復、不正な長さ・重複・非有限値と失敗時の出力保持を確認した。
- AMR 最大絶対誤差は粗格子16セルで 0.00103309526、32セルで 0.000264828071。総量ドリフトは両解像度で計測上 0 で、PR #462 と同じ表示値。時間とメモリの比較は未計測。
- Visual Studio のプロジェクトに新規4ファイルを登録し、`structure.txt` と Raven 配下の追跡対象1,195ファイルが一致することを確認した。

### 固定 2D AMR

- 基準は PR #463 を取り込んだ `961bb676`。閉矩形の固定 2:1 パッチで粗格子を1回、細格子を2回進め、共有の積分流束と4細セルの面積平均で同期する。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。警告は Debug 40件、Release 20件。内部、左下端、右上端のパッチで X・Y の界面収支、面積重み付き総量、被覆粗セルの同期、不正入力時の保持を確認した。既存 1D 回帰の表示値は前回と一致した。
- 1×2 の閉領域、終了時刻 0.02 の余弦場で、解析セル平均との最大絶対誤差は粗格子12×12で 0.0190569747、24×24で 0.00941183964。処理時間とメモリは未計測。
- Visual Studio のプロジェクトに新規2ファイルを登録し、`structure.txt` と Raven 配下の1,197ファイルの一致を確認した。

### 固定 3D AMR

- 基準は PR #464 を取り込んだ `af98beb6`。閉直方体の固定 2:1 パッチを追加し、3軸で積分流束を粗細双方に適用して被覆粗セルを8細セルの体積平均に同期する。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。警告は Debug 40件、Release 20件。内部と下側・上側の隅に接するパッチで、個別の界面収支、体積重み付き総量、同期、不正入力時の両格子保持を確認した。既存の 1D・2D 回帰にも合格した。
- 1×1.5×2 の閉領域、終了時刻 0.015 の余弦場で、解析セル平均との最大絶対誤差は粗格子8³で 0.035028272、16³で 0.0183139998。処理時間とメモリは未計測。
- 新規2ファイルを Visual Studio プロジェクトに登録し、`structure.txt` と Raven 配下の1,199ファイルの一致を確認した。

### FluxRegister と Refluxing の共通化

- 基準は PR #465 を取り込んだ `03bbe116`。1D・2D・3D の積分流束による粗側補正を `AMRFluxRegister` に集約した。物理単位の界面流束診断は既存の拡散入口から取得できる。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。警告は Debug 40件、Release 20件。
- 複数の細面・細時間刻みの蓄積、既適用の粗積分流束の差し引き、左右の符号、二重適用の防止、無効な補正結果に対する状態保持と再試行を確認した。
- 1D・2D・3D の界面収支と総量保存の回帰に合格。解析セル平均との最大誤差は共通化前と同じ表示値で、1D の総量ドリフトも計測上0だった。時間とメモリは未計測。
- 新規2ファイルを Visual Studio プロジェクトに登録し、`structure.txt` と Raven 配下の1,201ファイルが一致した。

### 固定 AMR 多階層化

- 基準は PR #466 を取り込んだ `dc8c9b70`。一次元固定 2:1 の単一子パッチ階層を追加し、各親ステップの2回の子更新、流束補正、被覆セルの同期を再帰的に行う。全階層の完了時に値と共通時刻を反映する。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。警告は Debug 40件、Release 20件。3階層で1・2・4回の更新、各階層の総量収支、被覆セル平均、既存の2階層実装との一致を確認した。不正配置、不安定な時間刻み、最細階層の計算失敗も検証した。
- 閉領域の余弦場を時刻0.012まで拡散した結果、解析セル平均との最大絶対誤差は最粗格子12セルで0.00225640356、24セルで0.000599596105。既存の固定 1D・2D・3D 回帰は合格。時間とメモリは未計測。
- 新規2ファイルを Visual Studio プロジェクトに登録し、`structure.txt` と Raven 配下の1,203ファイルの一致を確認した。

### AMR の細分化・粗視化

- 基準は PR #467 を取り込んだ `90609f9d`。一次元階層の末尾へ 2:1 の子パッチを追加し、または平均を親へ反映して末尾を削除する。範囲は呼び出し側が指定する。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。警告は Debug 40件、Release 20件。
- 1階層から3階層への細分化、線形場の補間、拡散後の細セル平均、1階層に戻した後の時間更新、総量と共通時刻の保持を確認した。不正範囲・最粗階層の粗視化・補間候補のオーバーフロー時は階層を保持した。
- 既存の多階層と固定1D・2D・3D回帰に合格。時間とメモリは未計測。

### AMR の動的 regrid

- 基準は PR #468 を取り込んだ `9dc6acd5`。一次元の最細パッチの移動・拡縮と、親セル勾配の2しきい値による配置判断を追加した。同期時刻は変更しない。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid` が成功。警告は Debug 40件、Release 20件。
- 重なりのある移動、拡大、縮小、重なりのない移動で、重複細セルの値、親セル平均、総量、時刻を確認した。移動後に拡散を再開し、勾配判定による追加・保持・削除も確認した。
- 不正範囲、不正しきい値、勾配・補間のオーバーフローでは階層を保持した。既存の固定・多階層 AMR 回帰にも合格した。時間とメモリは未計測。

### AMR の Thermal・Fluid 統合

- 基準は PR #469 を取り込んだ `3b5a2c47`。一様材料の断熱熱伝導と、一様密度・ゼロ端面せん断の接線速度拡散を一次元 AMR に接続した。
- Debug・Release x64 ビルドと両構成の `--test-adaptive-grid`、`--test-thermal-grid`、`--test-mac-fluid` が成功。警告は Debug 40件、Release 20件。
- 最粗格子16セル、単位長さの閉領域で64ステップを進め、中間でパッチを移動した。解析セル平均との最大絶対誤差は Thermal 0.00734713397 K、Fluid 0.00189831127 m/s。単位断面積当たりの最大変動は熱量 2.27373675e-13 J/m²、接線運動量 2.22044605e-16 kg/(m s)。
- 不正な物性、負の Kelvin 値、不安定な時間刻みでの値・時刻の保持を確認した。処理時間とメモリは未計測。

### AMR の GPU リソース

- 基準は PR #470 を含む `cc31cbe4`。一次元 AMR の階層メタデータと FP32 セル値を2本のストレージバッファに準備する。
- Debug・Release x64 ビルド、Debug の `--test-adaptive-grid`、Release の OpenGL・Vulkan・DX12 の `--amr-grid-resources` が成功。警告はアプリケーション Debug 40件、Release 20件、GPU 統合テスト 0件。
- 3階層の初期配置と再配置後の読み戻しが期待値と全バイト一致した。論理転送量と読み戻し量はそれぞれ128 B、再配置後136 B。FP32 の範囲外とバッファ容量超過の拒否、2本目の確保失敗後の解放・再試行、公開側の参照を解放した後の読み戻しを確認した。整数上限の実データ試験と実 VRAM 使用量は未計測。
- 新規2ファイルのプロジェクト登録と、`structure.txt` の1,205ファイルの一致を確認した。GPU の拡散計算と流束補正は後続。

### AMR の GPU 拡散・流束補正

- 基準は PR #471 を取り込んだ `d60b7439`。一次元の固定2階層で、細更新2回と粗側の流束補正・平均化を3 Dispatch で記録する。
- Debug・Release x64 ビルド、Debug の `--test-adaptive-grid`、Release GPU 統合テストが成功。初回アプリビルドは Debug 40件、Release 20件の警告。RHI の同一バッファ重複バインドを修正した後のインクリメンタルビルドと GPU 統合テストビルドは警告0件。
- OpenGL・Vulkan・DX12 の `--amr-diffusion` で同じ結果を確認した。粗72・細80セル、幅0.5、拡散率0.75、刻み0.01で、CPU との差の最大値は 6.33846e-7、総量変化は 2.57608e-7。左右の正軸積分流束は -0.0478658、0.0265676。
- 3回の Storage barrier、途中の読み戻し0回、被覆セルの平均化、不安定な時間刻みの拒否、部分記録失敗時の結果非公開と再記録防止を確認した。GPU 実行時間と実 VRAM は未計測。
- 新規4ファイルのプロジェクト登録と、`structure.txt` の1,209ファイルの一致を確認した。

### Phase 9 の完了検証

基準は PR #472 を取り込んだ `333e4f7e`。Debug・Release x64 と Release GPU 統合テストのビルドが成功した。警告は順に40件、20件、0件。`--test-adaptive-grid` は界面収支、保存則、動的 regrid の重複値・時刻・失敗時保持を含め合格した。OpenGL・Vulkan・DX12 の `--amr-diffusion` はすべて合格。CPU との差の最大値は 6.33846e-7、総量変化は 2.57608e-7。

Release x64 の `--benchmark-amr-grid` は長さ1の閉領域の余弦初期条件を時刻0.025まで拡散し、解析セル平均との最大誤差が 3e-4 以下になる最小の候補を各方式で選んだ。候補は4〜128セルを4刻み。AMR は領域中央半分を 2:1 で細分化する。時刻0の配列初期化と解析誤差の評価を除き、各方式の時間更新をウォームアップ後に7回計測した中央値を採用した。

| 方式 | 粗／細セル数 | 粗ステップ数 | 最大誤差 | 総量変化 | 時間 (ms) | 格子値 (B) | 格子値＋作業配列 (B) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| AMR | 32／32 | 256 | 2.64828071e-4 | 0 | 0.1685 | 512 | 1,280 |
| 一様 | 16／0 | 64 | 2.46836980e-4 | 0 | 0.0014 | 128 | 256 |

この滑らかな一次元のケースでは、一様格子の時間・論理容量が小さい。容量は格子の値と作業配列の論理容量。FluxRegister のノード、アロケータ管理、プロセス使用量、実 VRAM は含まない。

Release x64 の `--benchmark-sparse-tiles` は96³格子の3占有率で Laplacian 出力が一致した。

| アクティブタイル | Dense Apply (ms) | Sparse Apply (ms) | Dense (B) | Sparse (B) |
| ---: | ---: | ---: | ---: | ---: |
| 27／1,728 | 1.2821 | 0.0683 | 14,607,424 | 328,695 |
| 216／1,728 | 1.2077 | 0.5939 | 14,607,424 | 2,629,560 |
| 1,728／1,728 | 1.1948 | 7.7804 | 14,607,424 | 21,036,480 |

Sparse と AMR の時間・容量比較、粗細界面の保存、動的再配置の安全性を確認し、Phase 9 の完了条件を満たした。

## Phase 10 の検証記録

### 数値基盤の依存関係と実行契約

基準は PR #473 を取り込んだ `f5523945`。対象は `Numerical` 内の C++ ファイル、Domain の接続箇所、既存の CPU・GPU テスト入口。

| 確認項目 | 結果と根拠 |
| --- | --- |
| 階層・依存 | 65ファイルのリポジトリ内直接 include を抽出した。Numerical 内部の82件に未解決パスとファイル単位の循環がなく、Domain への直接の逆依存もなかった。Linear は Execution/CPU の内積を参照し、Execution 側の GPU Poisson は Linear を参照する。Execution を一括して扱うと相互依存に見えるため、CPU と GPU を分けて評価した。 |
| 設計上の配置との差 | 実装の AMR は Grid と同階層。GPU 実行計画は Execution 直下にある。Grid の Sparse 索引は Engine の `FlatHashMap` と `HeapAllocator` を使い、Transport は AMR・Grid・Boundary にも直接依存する。設計図は配置候補として扱い、分離の効果がある場合に限って移動を検討する。 |
| 静的な内側ループ | Dense の `LaplacianInterior<true/false>` は連続／一般 stride を静的に選ぶ。Sparse の `ApplyLaplacian7Point` と固定 AMR の内側は具体型の配列演算。互換 `Solve` の virtual `Apply` は反復中のベクトル全体に対する呼び出しで、セル単位には入らない。確認はソースの呼び出し経路に基づく。 |
| Dense／Sparse／AMR | Dense の物理 Dirichlet と Sparse の欠損セルゼロ背景は、それぞれの境界契約。既存の比較では外側サンプル値を揃える。AMR は未被覆粗セルと細セルを体積で重み付けし、粗細補正後に被覆粗セルを同期する。 |
| CPU／GPU | CPU 求解は L2 実残差で停止し、GPU Poisson は FP32 固定反復で最大絶対残差を記録する。AMR GPU は一次元固定2階層で、3 Dispatch の間と終了後にバリアを置き、最後だけ読み戻す。動的 AMR と Thermal・Fluid の AMR は CPU 参照経路。 |

#### Legacy 整理の候補

| 経路 | 利用箇所と扱い |
| --- | --- |
| 動的 `Solve` と `LinearOperator` | MAC 圧力求解と電磁気の Poisson は具体型で `SolveStatic` を使う。動的入口は `PhysicsFieldSelfTests.cpp` の失敗条件・比較・ベンチマークと、`GPUParallelReductionIntegrationTests.cpp` の GPU Poisson 用 CPU 基準に残る。`PoissonOperator` と電磁気の `FreePotentialOperator` にも基底型の依存がある。次の候補は CPU 基準の静的化。互換入口の削除は利用箇所の移行と外部互換性の判断後とする。 |
| Thermal の座標変換 fallback | `GridTemperatureField::FindCell` の旧座標経路は `TryGetNumericalGeometry` が失敗する格子の参照を維持する。`ThermalWorldSelfTests.cpp` にこの挙動の回帰があるため、互換対象を決めてから扱う。 |
| 専用 Laplacian | Dense の連続／任意 stride はメモリアクセス条件が異なる。Sparse は面 halo を準備したタイル内を走査し、低占有率で有効。個別経路の根拠は Phase 3 と Phase 9 の比較に記録済み。 |

#### 回帰と再計測

Debug・Release x64 と Release GPU 統合テストのビルドは成功。警告は順に40件、20件、0件。両構成で `--test-numerical-grid`、`--test-grid-differential`、`--test-adaptive-grid`、`--test-linear-solver`、`--test-thermal-grid`、`--test-electromagnetism`、`--test-mac-fluid` が合格。

OpenGL・Vulkan・DirectX 12 で `--poisson` と `--amr-diffusion` が合格。Poisson の全ケースで CPU 解との最大差は 5.24521e-6、GPU 最大絶対残差は 9.34601e-5 以下。各ケース259 Dispatch・259 Storage barrier、反復中の読み戻し0回。AMR の CPU との差の最大値は全バックエンドで 6.33846e-7、総量変化は 2.57608e-7。

Release の `--benchmark-amr-grid` は誤差・総量・論理容量が Phase 9 と一致。中央値は AMR 0.1675 ms、一様格子 0.0014 ms（Phase 9 は 0.1685 ms、0.0014 ms）。`--benchmark-sparse-tiles` は3占有率で Dense と Sparse が一致し、容量は Phase 9 と同じ。Sparse Apply の中央値は27タイルで 0.0619 ms、216タイルで 0.5980 ms、1,728タイルで 8.2679 ms（Phase 9 は 0.0683、0.5939、7.7804 ms）。低占有率での Sparse と全占有での Dense の優位性は共通。単一環境での再計測であり、数％の差の再現性は未評価。

### 精度・保存則・性能・利用箇所の追加検証

`f0c6848c` の親 `f5523945` からの変更は検証文書2件のみ。そのアプリケーション成果物を使用し、Debug・Release x64 の `--test-multigrid` と次の Release ベンチマークがすべて成功した。精度・保存則は上記 CPU・GPU 回帰も参照。

| 検証 | 実測と基準との照合 |
| --- | --- |
| 微分 | 48³ で Dense と Sparse の最大差 0（許容 1e-12）。Dense 内部 49.767、境界 74.947、Sparse 1.816 ns/セル。Phase 3 は 49.901、74.796、6.783 ns/セル。Sparse の現在の経路は変更のない面 halo を再利用する。 |
| 線形ディスパッチ | 互換・静的の両経路で、8³／32³ の反復数44／189、L2 残差 3.27381416e-7／4.63884612e-6、最大誤差 4.57338056e-10／2.32145303e-10 が一致。最大誤差は 1e-6 未満。初回の8³は 3.6615／3.6447 ms。単独再測定では8³が 1.4880／1.4882 ms、32³が 439.6913／438.5544 ms。Phase 5 は 1.4710／1.4761 ms と 443.1004／443.1357 ms。 |
| Multigrid | 8³・32³・64³ の PCG と Multigrid が相対残差 1e-9 以下。準備込み中央値は PCG 1.4911／439.6649／7,348.3623 ms、Multigrid 0.6384／168.5213／4,073.9345 ms。 |
| AMR／Sparse | AMR と一様格子の分析誤差・総量変化・格子と作業配列の論理容量は Phase 9 の記録と一致。Sparse は全3占有率で Dense と出力が一致し、論理容量も一致した。 |

`GetProcessMemoryInfo` によるピークワーキングセットは、Release の微分・線形ディスパッチ・Multigrid・AMR 比較・Sparse 比較で順に 14,479,360／13,987,840／64,417,792／9,379,840／74,756,096 B。各値は同一プロセス内の全ケースとランタイムを含む。DX12 Poisson は18回成功し、Windows のプロセス別 Dedicated Usage をサンプリングしたが該当 PID に非ゼロ値を採取できなかった。実 VRAM は未計測。Poisson の GPU 論理容量は105／4セルで 7,620／324 B。

旧 `Solve` のリポジトリ内呼び出しは、アプリ側の `PhysicsFieldSelfTests.cpp` の回帰・ベンチマークと、GPU テスト側の `GPUParallelReductionIntegrationTests.cpp` の CPU 比較に確認した。基底型は `PoissonOperator`、電磁気の `FreePotentialOperator`、テストの `TwoCellOperator` で継承される。Thermal の互換座標変換は `GridTemperatureField::Create` から `FindCell` に到達し、`ThermalWorldSelfTests.cpp` で精度制約のある旧格子をカバーする。`DenseSDFGrid::TryGetDistanceView` も同じ Geometry 変換を使い、こちらは変換できない場合に失敗を返す。リポジトリ外の利用は未確認。

対象の回帰と数値許容値を満たし、追加検証を完了した。旧 API の移行判断と Legacy 整理の結果は次節に記録する。GPU の多階層・動的再配置後の計算は現行の固定2階層 GPU 経路の対象外。

### Legacy 整理と Phase 10 の完了判定

- GPU Poisson 統合テストの CPU 比較2箇所を `SolveStatic<JacobiPreconditionedCG>` に移行した。電磁気の内部型 `FreePotentialOperator` は既存の静的求解に使うメソッドと数値処理を維持し、互換基底への依存を外した。
- 公開 `Solve` と `LinearOperator` はアプリケーションの互換回帰・比較ベンチマークで引き続き使用する。Thermal の座標変換は従来格子の回帰が利用する。Dense の連続／任意 stride と Sparse の面 halo 経路は適用条件と計測に根拠があるため維持する。
- Debug・Release x64 と Release GPU 統合テストのインクリメンタルビルドが成功し、いずれも警告0件。両構成で線形求解・電磁気・熱格子の回帰が合格した。
- OpenGL・Vulkan・DirectX 12 の GPU Poisson が全6ケース合格。CPU の反復数は105セルで14、4セルで3。L2 残差は 4.98394e-13、2.08119e-14。全ケースで GPU 解の最大差は 5.24521e-6、GPU 最大絶対残差は 9.34601e-5 以下で、移行前と同じ表示値。
- Phase 10 の検証と移行判断を完了した。公開 API のリポジトリ外での利用と実 VRAM 使用量は未確認。


## 2026-12-25 の横断同期記録（文書のみ）

照合基準: master ec386e3a517dd654d96cd22752b647521c0839a2（PR #590）。上記の各 Phase の基準コミットや実測結果は変更しない。Phase 0 はベースライン文書・Phase 1 の PR #445 参照・ロードマップの完了チェックに合わせてステータス表を訂正した。

| 領域 | 採用範囲の記録・現行入口 |
|---|---|
| Numerical | 既存 Phase 0〜10 の採用範囲は完了。固定 1D / 2D / 3D AMR、動的 1D、GPU 固定 1D 2 階層など個別の適用条件を維持。多次元動的 AMR と一般的 GPU 求解は別候補。 |
| Conservation / MassProperties | [現行実装状況](../Conservation/Audit/ConservationImplementationStatus.md) に CC01 / MP01〜MP03 と既存ギャップの追跡を追加。共通 Collector / Budget / Ledger は未認定。 |
| 高度数値解析・最適化 | [AN / AC](../../../roadmap/new/computational_science/Raven_Advanced_Numerical_Roadmap.md)、[LO / LA](../../../roadmap/new/computational_science/Raven_Large_Scale_Optimization_Roadmap.md) に実施記録。陰的輸送、Math 汎用求解と FEM への利用を確認。 |
| Continuum | [CM / CA](../../../roadmap/new/computational_science/Raven_Continuum_Roadmap.md) の採用範囲に静的・動的線形 FEM、静的非線形 FEM、matrix-free 線形作用、平均節点圧力を追加済み。非線形動的 FEM、接触、汎用 World 統合は別候補。 |
| Control / Stochastic / Signal | [Control](../../../roadmap/new/computational_science/Raven_Control_Roadmap.md)、[Stochastic](../../../roadmap/new/computational_science/Raven_Stochastic_Roadmap.md)、[Signal](../../../roadmap/new/computational_science/Raven_Advanced_Signal_Roadmap.md)。制御、Langevin 粒子、信号・GPU実行と既存利用点はそれぞれの記録を参照する。 |
| Engine Integration / Ragdoll | [EI](../../../roadmap/new/computational_science/Raven_Engine_Integration_Roadmap.md) の採用範囲と [RC18](../../../roadmap/new/computational_science/Raven_Ragdoll_Contact_Roadmap.md) の結果を参照。RC18 は承認済み自由重力速度上限 3.5 m/s と他の数値・性能条件を満たし、固定 1 機種・1 Asset・静的水平床の条件で採用。目視・別 Asset / 機種・動く床等は未検証。古い Master Roadmap の自由 Ragdoll 未達記録より RC18 の詳細記録を優先する。 |

[横断設計](../Architecture/PhysicsSubsystemIntegration.md) は現行の責務と依存境界を示す。今回の作業は Markdown のみで、新規 C++ / Shader / VS 登録変更、全ソースの依存再監査、独立ビルド・実行、性能測定、L5/L6 の新規認定は行わない。基準 SHA の GitHub Debug / Release x64 チェック成功は確認したが、全専用スイートの再実行を意味しない。各テストの過去実績は上記の詳細記録を正本とする。

## PSI00〜PSI12 物理サブシステム統合（2026-12-26）

[PSIロードマップ](PhysicsSubsystemIntegrationRoadmap.md)の採用範囲を実装し、終了監査を行った。上のPhase 0〜10とは別の番号である。

| ID | 状態 | 記録 |
|---|---|---|
| PSI00〜PSI10B | VERIFIED（記載した条件の範囲） | [PR #594〜#603の一覧](../Conservation/Audit/ConservationImplementationStatus.md#71-実施したpr) |
| PSI11 | VERIFIED（記載した条件の範囲） | [範囲、許容値、性能、試験の結果](PhysicsSubsystemIntegrationResults.md) |
| PSI12 | 文書のみ | [G01〜G13の終了監査](../Conservation/Audit/ConservationImplementationStatus.md#7-psi00psi12-終了監査2026-12-26) |

終了監査の7.5に挙げた6件（G04、G05、G06、G08、流体↔剛体の位置補正、荷重のない線形動的FEM）は、2026-12-27に修正した。変更、確認した範囲、残ることは[第8章](../Conservation/Audit/ConservationImplementationStatus.md#8-75の修正2026-12-27)にある。

## 更新記録テンプレート
Task ID / Phase / 状態 / コミット / 対象ファイル / ビルド設定 / テスト・結果 / 計測条件・値 / 未検証事項 / 次の課題。
