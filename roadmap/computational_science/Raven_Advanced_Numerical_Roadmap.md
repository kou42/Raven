# Raven Advanced Numerical Roadmap — Phase 2

2026-12-15 / AN00 設計承認済み（文書のみ、ビルド・テスト未実施）。
根拠: [Master](Raven_Computational_Science_Roadmap.md) Phase 2（CS-S04）、[CS0 Baseline](Raven_Computational_Science_CS0_Baseline.md)、[CS0 Completion Roadmap](Raven_Computational_Science_CS0_Completion_Roadmap.md)（CSV05 ADR）。
確定設計は [AN00 Baseline](Raven_Advanced_Numerical_AN00_Baseline.md) を正とし、本書と相違する場合は Baseline を優先する。

## 1. Existing Assets

基準 SHA `42dfc163c97d37f9ff72a25256639a41ee8f08db` の公開ヘッダーと呼出箇所を確認した。全実装の再監査ではない。

| 既存資産 | 確認した内容 | Phase 2 での扱い |
|---|---|---|
| Math/Numerical/LinearAlgebra/SparseMatrix.h | COO→CSR、block CSR、`Apply(span<const T>, span<T>) -> bool`、`GetDiagonal`。入出力は別領域 | GMRES の入力演算子としてそのまま使う（`MatrixFreeOperator` を満たす）。変更しない |
| Math/Numerical/LinearAlgebra/MatrixFreeSolver.h | `MatrixFreeOperator` concept（`GetSize`、`Apply`）、`MatrixFreeStatus`（Converged / IterationLimit / InvalidInput / OperatorFailure / PreconditionerFailure / Breakdown）、`MatrixFreeResult`、`SolveMatrixFreeCG/PCG`、前処理 callable `(input, output) -> bool` | GMRES はこの concept・状態・結果型・前処理形式を再利用する。既存 CG/PCG は変更しない |
| Math/Numerical/LinearAlgebra/DenseIterativeSolver.h | `IterativeSolveOptions`（相対真残差の許容値、`b = 0` は絶対残差、最大反復数）、dense Jacobi/GS/CG/PCG | 停止基準の定義を共有する。既存型にフィールドを追加しない |
| Math/Numerical/LinearAlgebra/DenseMatrix.h | 部分ピボット付き `LUDecompose` / `LUSolve`（固定次元 N） | 小規模直接解の独立参照に使う |
| Physics/Numerical/Linear/{LinearSolver, LinearOperatorConcept, LinearSolveTypes}.h | double 専用、`LinearMethod` は Jacobi / CG / JacobiPreconditionedCG、`IsSymmetricPositiveDefinite` を要求 | CSV05 ADR（現状維持）に従い変更しない。Physics 経路への GMRES 追加は対象外 |
| Physics/Numerical/Transport/GridTransport.h | 上流移流＋拡散の陽的輸送。流出係数合計が 1 を超えると `UnstableStep` | Application 候補（§4）。既存関数と GridTemperatureField は変更しない |

疎・matrix-free 線形系の既存呼出箇所（Geometry/Processing/SurfaceProcessing.cpp、Geometry/Advanced/AdvancedGeometry.cpp、Geometry/Implicit/ImplicitGeometry.cpp、Math/DifferentialGeometry/TriangleMeshAnalysis.inl、Physics/Electromagnetism/GridElectromagnetism.cpp、Physics/Fluid/MacFluidReference.cpp）は、確認した範囲ではすべて SPD 前提の PCG（Math の `SolveMatrixFreePCG` または Physics の `JacobiPreconditionedCG`）を使う。非対称な疎線形系を解く既存呼出箇所は確認できなかった。Math/Numerical/Nonlinear/NewtonSystem の Jacobian は非対称になりうるが、固定次元 N の dense 部分ピボット LU で解いており、GMRES の対象としない。

## 2. 層と依存

- GMRES は Raven::math、Math/Numerical/LinearAlgebra に置く。依存は Math と標準ライブラリのみ。Math は Physics に依存しない（既存方針）。
- Application の演算子は利用側（Physics/Numerical/Transport）に置き、Physics → Math の既存依存方向を守る。
- Physics の `LinearMethod` 列挙・`LinearOperatorLike` は変更しない。

## 3. GMRES の方針（詳細は Baseline）

restart 付き GMRES(m)、Arnoldi は Modified Gram-Schmidt、条件付き再直交化 1 回、Givens 回転で最小二乗を逐次更新、右前処理（残差は前処理なしの b − A·x）、happy breakdown 時の解更新、呼出側が再利用できる Krylov workspace。収束判定は終了時の真残差で行う。

## 4. Application 候補

上流移流＋拡散の後退 Euler（陰的）輸送演算子 `I − dt·L`。L は既存 `ComputeClosedGridTransport` と同じ面・上流重み・不透過外周の離散化。移流項により非対称で、陽的経路が `UnstableStep` を返す dt でも解ける。保存性（閉領域で総量不変）と、小さな dt での陽的経路との一致を独立に検査できる。2026-12-15 の AN00 承認で採用を確定した。

## 5. 実装順序

| ID | 成果物 | 完了条件 |
|---|---|---|
| AN00 | 既存資産、依存、GMRES 契約、Application、検証計画 | 本書と Baseline の承認 |
| AN01 | Math の matrix-free GMRES(m) と workspace | 小規模 LU 参照との一致、SPD で CG と同等、非対称、restart 境界、happy breakdown、零 RHS、非有限・寸法不一致、演算子/前処理失敗、反復上限、Krylov 基底の直交性 |
| AN02 | 承認済み Application（陰的輸送演算子） | LU 参照・保存性・陽的経路との一致、陽的不安定 dt での求解、既存輸送・熱の結果非変更 |
| AN03 | 回帰・計測・文書 | MSVC x64 Debug/Release、関連回帰、include 解析、時間・反復数・workspace・割当、未検証範囲 |

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。2026-12-15 にユーザーが AN01〜AN03 の一括実施を承認した。AN01〜AN03 は実装済み（記録は §9〜§11。MSVC x64 Debug/Release で実行済み）。

## 6. Advanced Candidates

Master Phase 2 の選択指針表（MINRES、BiCGSTAB、LSQR/LSMR、Lanczos/Arnoldi）と ILU/IC は、需要と検証根拠を得てから別途承認する。flexible GMRES（反復ごとに変わる前処理）、左前処理、block GMRES、混合精度は初期対象外。

2026-12-15 にユーザーが「先に計測を用意して実装する」順序で AC00〜AC03 の一括実施を承認した（記録は §12）。2026-12-16 にユーザーが LSQR/LSMR と Lanczos/Arnoldi の実施を承認し、同じ順序（計測先行）で AC04〜AC07 として実施した（記録は §13）。

| ID | 成果物 | 完了条件 |
|---|---|---|
| AC00 | 解法を追加しない計測（非対称の陰的輸送、3D Poisson の前処理効果、合成の疎 KKT） | 既存 GMRES・CG/PCG の反復数・適用回数・時間・保持容量・割当回数の記録、CSR 組み立ての一致 |
| AC01 | Math の matrix-free BiCGSTAB と workspace | LU・Thomas 参照、SPD で CG と一致、破綻 3 種、失敗注入、反復上限、Jacobi、float、warm 割当 0 回 |
| AC02 | ILU(0) / IC(0) 前処理 | パターン上で (L·U)_ij = a_ij・(L·Lᵀ)_ij = a_ij、三重対角・密パターンで完全分解、零・非正ピボット等の失敗、前処理効果、適用の割当 0 回 |
| AC03 | Math の matrix-free MINRES（SPD 前処理） | 不定値の LU 参照、残差の単調性、既存 `SolveKKTSystem` との一致、SPD 前処理・IC(0)、非正前処理・特異の Breakdown、失敗注入、float、warm 割当 0 回 |
| AC04 | 解法を追加しない計測（勾配作用素の長方形最小二乗、3D Poisson と 3D 上流移流＋拡散の固有値） | 既存 CG（正規方程式・逆反復）と冪乗法の反復数・適用回数・時間・割当回数、解析解との一致 |
| AC05 | 転置作用の契約と Math の matrix-free LSQR / LSMR | 擬似逆行列（過決定・劣決定・ランク落ち）・正規方程式 LU（減衰）参照、適合系、残差の単調性、零 RHS・初期値、無効入力、A/Aᵀ の失敗注入、反復上限、float、warm 割当 0 回、疎な勾配作用素で CG と一致 |
| AC06 | Math の Lanczos（対称の疎固有値、thick restart） | 指定した固有値・固有ベクトル、再始動、重複固有値、不変部分空間、全空間と既存 `JacobiEigenvalue`、無効入力、失敗注入、再始動上限、float、warm 割当 0 回 |
| AC07 | Math の Arnoldi（一般の疎固有値、implicit restart） | 複素固有値（3 種の並び）、共役対の境界、非正規 Toeplitz の解析解、対称で Lanczos と一致、全空間、無効入力、失敗注入、再始動上限、float、warm 割当 0 回 |

## 7. Verification / Completion Criteria

Master の CS-S06 に従う。独立参照は固定次元 LU による直接解。真残差は終了時に b − A·x を直接計算する。閾値は事前に固定し、失敗を隠すために緩めない。固定 seed の行列、compiler、構成、コマンドを記録する。AN00〜AN03 の承認済み範囲と一つの Application が検証されれば Phase 2 完了とする。Advanced Candidates の全実装は不要。

## 8. AN00 Record

2026-12-15 ユーザー承認。AN01 は別途開始承認を要する。文書のみで、ビルド・テストは対象外。API のコンパイル適合性、収束性、性能は未検証。

## 9. AN01 Implementation Record

2026-12-15 実装。基準 SHA `42dfc16`、実装コミット `0369f90`。

- 追加: `Math/Numerical/LinearAlgebra/GmresSolver.h/.inl`（`GmresOptions`、`GmresWorkspace`、`SolveMatrixFreeGMRES`、`SolveMatrixFreePreconditionedGMRES`）、`Root/Tests/AdvancedNumericalGmresTests.cpp`。登録: `Raven.Foundation.Items.props`、`Raven.Foundation.vcxproj.filters`、`structure.txt`。
- 既存の `MatrixFreeOperator`、`MatrixFreeStatus`、`MatrixFreeResult`、`IterativeSolveOptions`、`MatrixFreeJacobi` を変更せずに再利用した。
- Baseline §3 で AN01 確定とした数値基準: happy breakdown は「直交化後ノルム ≤ 直交化前ノルム × ε × 16」、再直交化は「直交化後ノルム < 直交化前ノルム / √2」で 1 回まで。Krylov 次元は min(m_Restart, n)（n = 0 は 1）。
- 検証項目: 非対称 n = 8, 16（各 20 seed、restart 1, 3, n−1, n, n+5）の LU 参照との一致（差 ≤ 1e−9）と真残差 ≤ 1e−12、restart ≥ n で反復 ≤ n と ‖VᵀV − I‖ ≤ 1e−12、happy breakdown（固有値 2 種の対角行列で 2 ステップ、単位行列で 1 ステップ）、SPD で MatrixFree CG と一致（差 ≤ 1e−10）、零 RHS・初期値が解・空の系、InvalidInput 7 種、演算子失敗（false / NaN、初期残差・Arnoldi・2 cycle 目）、前処理失敗（false / NaN）、零行列で Breakdown、反復上限、Jacobi 右前処理、float（真残差 1e−5、LU 差 1e−4、直交性 1e−5）、1 次元上流移流＋拡散の CSR（n = 200）を Thomas 法と照合、warm 求解の割当 0 回と決定性。
- 検出力の確認（一時的な改変で、コミットしていない）: Givens の符号反転で 5 項目、再直交化の無効化で 2 項目（直交性）、MGS 係数の 1e−6 相対誤差で 1 項目が失敗した。
- 観測: 行ごとに 1〜1e4 倍の尺度を持つ非対称行列（n = 16）では、前処理なし GMRES(8) の反復数が g++/clang（Linux）で 1000 回（上限、未収束）、MSVC で 904 回（収束）と異なった。Jacobi 右前処理では両環境とも 16 回で収束した。テストは「前処理なしが未収束、または前処理ありの方が反復が少ない」を判定しており両環境で合格。差の原因は調べていない。

## 10. AN02 Implementation Record

2026-12-15 実装。実装コミット `0674c7c`。

- 追加: `Physics/Numerical/Transport/ImplicitGridTransportOperator.h/.cpp`（A = I − T、`Create`、`GetSize`、`Apply`、`GetDiagonal`）、`Root/Tests/AdvancedNumericalTransportTests.cpp`。登録: `Raven.Runtime.Items.props`、`Raven.Runtime.vcxproj.filters`、`structure.txt`。
- 既存の `ComputeClosedGridTransport`、`TransportSchemes`、`GridTemperatureField` は変更していない（差分なし）。面の重みは既存の `ComputeUpwindWeights` / `AccumulateConservativeFlux` を使う。
- 検証項目: A·u = u − change（陽的経路の増減量）との差 ≤ 1e−15、移流ありで非対称・速度 0 で対称、列和 1（保存）、非対角 ≤ 0、陽的経路が UnstableStep を返す dt で GMRES+Jacobi が収束し LU 参照（n = 60）との差 ≤ 1e−11、総量保存（相対 1e−11）、非負性の維持、陰的と陽的の 1 ステップ差の比（h を半分にしたとき）が [3.5, 4.5]、速度 0 で MatrixFree CG と一致、無効入力 6 種、速度配列を破棄した後も結果が同じ。
- 1 ステップ差の比は最初に h = 0.08, 0.04, 0.02 で測ったところ 3.03, 3.37 で範囲外だった。漸近域に入っていないためで、閾値は変えずに h = 0.01, 0.005, 0.0025 に変更し、比 3.792, 3.890 を得た（全環境で同じ値）。
- 既存 `ThermalWorldSelfTests`（main.cpp から呼ばれる assert 判定の自己テスト）は、対象ファイルに変更がないため実行していない。

## 11. AN03 Implementation Record

2026-12-15 実装。実装コミット `fbaf0a6`。

- 追加: `Root/Tests/AdvancedNumericalBenchmarks.cpp`、`scripts/audit-advanced-numerical-includes.py`、`scripts/test-windows-advanced-numerical.ps1`（exe は `.\` 付きで起動）。

### 検証結果

| 環境 | 構成 | 結果 |
|---|---|---|
| Linux g++ 13.3.0 | `-O0`、`-O2 -DNDEBUG`、`-O1 -fsanitize=address,undefined` | GMRES / Transport テスト合格 |
| Linux clang 18.1.3 | `-O0`、`-O2 -DNDEBUG` | GMRES / Transport テスト合格 |
| Windows MSVC 19.51.36260（VS 18 Community）x64 | Debug（`/Od /MTd`）、Release（`/O2 /DNDEBUG`）、`/W4` | GMRES / Transport テストと計測の判定に合格。build.log の警告は既存 `Core/Containers/FlatHashMap.h(36)` の C4324 のみで、新規ファイルの警告・エラーは 0 |
| include 監査 | `audit-advanced-numerical-includes.py --cxx g++` / `clang++` | 合格。Math 255 ファイルに Physics の include なし、新規ヘッダー 2 件が単独コンパイル可、登録漏れなし |

### 計測値（MSVC x64 Release、i9-10900K。時間は 5 回中央値の参考値）

陰的輸送演算子（diffusion 0.5、速度 [−2, 2] の一様乱数、dt = 1、固定 seed）、許容値 1e−10。

| ケース | n | 反復 | 求解 ms | workspace B | 割当 cold / warm |
|---|---|---|---|---|---|
| GMRES(10) 64³ | 262,144 | 50 | 805.93 | 27,264,184 | 8 / 0 |
| GMRES(10)+Jacobi 64³ | 262,144 | 45 | 721.35 | 27,264,184 | 8 / 0 |
| GMRES(30) 64³ | 262,144 | 48 | 1200.28 | 69,214,424 | 8 / 0 |
| GMRES(30)+Jacobi 64³ | 262,144 | 44 | 1097.96 | 69,214,424 | 8 / 0 |
| PCG(Jacobi)、速度 0 64³ | 262,144 | 27 | 193.55 | − | 4 / 4 |
| GMRES(30)+Jacobi、速度 0 64³ | 262,144 | 27 | 714.18 | 69,214,424 | 8 / 0 |

16³・32³ を含む全行と Debug の値は `AdvancedNumericalBenchmarks` の出力で得られる。演算子構築は 64³ で 12.17 ms。Linux（Xeon 2.30GHz、g++ `-O2 -DNDEBUG`）でも反復数・残差・workspace・割当回数は MSVC と同じ値だった。

### 未検証・残課題

- 対称（速度 0）の同じ系で、GMRES(30)+Jacobi は PCG と同じ反復数 27 で約 3.7 倍の時間がかかった。MGS の O(j·n) 直交化と、既存 `MatrixFreeNorm`（hypot の逐次累積）をノルムに使っていることが候補だが、プロファイルしておらず原因は確認していない。SPD 系は既存 PCG 経路を使う方針（CSV05 ADR）を維持する。
- m = 30、n = 262,144 で workspace は約 69 MB。Baseline §5 の見積りどおり (m + 1)·n が支配的で、大規模問題では m の選択が必要。
- 新規テスト・計測はどの vcxproj にも含まれず CI では実行されない（CI は `ImplicitGridTransportOperator.cpp` を Raven.Runtime としてビルドする）。
- Foundation / Runtime プロジェクト全体の MSBuild はローカルで実行していない。
- 時間は 1 台・5 回中央値で、反復間のばらつきは計測していない。メモリは workspace の保持容量で、プロセスのピーク常駐量は計測していない。
- Advanced Candidates（§6）は未着手。

AN00〜AN03 の承認済み範囲と Application（陰的輸送演算子）を上記のとおり実装・検証した。§7 の Phase 2 完了条件に対する記録とする。

## 12. AC00〜AC03 Implementation Record（Advanced Candidates）

2026-12-15 実装。基準 SHA `3be8bc9`。実装コミット: AC00 `abcf6c9`、AC01 `65746ef`、AC02 `0a233fa`、AC03 `8004721`。

### 追加・変更したもの

- AC00: `Root/Tests/AdvancedCandidatesBenchmarks.cpp`（解法を追加しない計測）。陰的輸送演算子は 7 色の探査ベクトル（色 (x + 2y + 3z) mod 7）で CSR に組み立て、元の演算子との差を確認する（MSVC 最大 1.42e−14）。
- AC01: `Math/Numerical/LinearAlgebra/BiCGStabSolver.h/.inl`（`BiCGStabWorkspace`、`SolveMatrixFreeBiCGSTAB`、`SolveMatrixFreePreconditionedBiCGSTAB`）。右前処理、1 反復 = (ρ, α) 更新 1 回（通常は適用 2 回）、workspace はベクトル 6 本。
- AC02: `Math/Numerical/LinearAlgebra/IncompleteFactorization.h/.inl`（`IncompleteLU0`、`IncompleteCholesky0`）。`SparseMatrix<T, 1>` から作り、前処理 callable として渡す。作れない場合は nullopt（既存 `MatrixFreeJacobi::FromDiagonal` と同じ形）。
- AC03: `Math/Numerical/LinearAlgebra/MinresSolver.h/.inl`（`MinresWorkspace`、`SolveMatrixFreeMINRES`、`SolveMatrixFreePreconditionedMINRES`）。前処理は SPD を要求し、rᵀ·M⁻¹·r ≤ 0（r ≠ 0）は既存 PCG と同じく Breakdown。残差推定が許容値に達したら真残差を測り、未達なら再始動する。
- テスト: `Root/Tests/AdvancedCandidates{BiCGStab,IncompleteFactorization,Minres}Tests.cpp`、共有部品 `Root/Tests/AdvancedCandidatesTestSupport.h`。
- 登録: `Raven.Foundation.Items.props`、`Raven.Foundation.vcxproj.filters`、`structure.txt`、`scripts/audit-advanced-numerical-includes.py`、`scripts/test-windows-advanced-numerical.ps1`（Debug は計測を `--quick` で実行）。
- 既存の `MatrixFreeSolver`、`GmresSolver`、`SparseMatrix`、Physics の線形ソルバーは変更していない。

### 検証結果

| 環境 | 構成 | 結果 |
|---|---|---|
| Linux g++ 13.3.0 | `-O0`、`-O2 -DNDEBUG`、`-O1 -fsanitize=address,undefined` | AC01〜AC03 テスト、既存 GMRES / Transport テスト、計測（`--quick`）の判定に合格 |
| Linux clang 18.1.3 | `-O0`、`-O2 -DNDEBUG` | 同上 |
| Windows MSVC 19.51.36260 x64（i9-10900K） | Debug（`/Od /MTd`）、Release（`/O2 /DNDEBUG`）、`/W4` | 全テストと計測の判定に合格（commit `8004721` の新規 clone）。build.log の警告は既存 `Core/Containers/FlatHashMap.h(36)` の C4324 のみで、新規ファイルの警告・エラーは 0 |
| include 監査 | `--cxx g++` / `clang++` | 合格。新規ヘッダー 5 件が単独コンパイル可、Math に Physics の include なし、登録漏れなし |

- 検出力の確認（一時的な改変で、コミットしていない）: BiCGSTAB の β の符号反転で 2 項目、ω を 0.9 倍で 1 項目が失敗。ILU(0) の更新係数の 1e−6 相対誤差で 6 項目、IC(0) の内積の 1e−6 相対誤差で 4 項目、IC(0) の後退代入の符号反転で 5 項目が失敗。MINRES の δ の符号反転で 9 項目、Lanczos の 3 項目目の省略で 16 項目、φ を 0.999 倍で 2 項目、w の更新から ε 項の省略で 1 項目（残差の単調性）が失敗。
- BiCGSTAB の半ステップで「漸化式の残差は許容値以下だが真残差は未達」の場合の再始動を常に収束扱いに変えても、テストは失敗しなかった（この分岐を通る問題をテストに含めていない）。
- g++ `-O2` では計測ファイルで `-Wmismatched-new-delete` の警告が 2 件出る（テスト用に置き換えた `operator new` / `delete` と `SparseMatrix::FromCOO` の一時配列の組み合わせを指す）。原因の詳細は調べていない。MSVC と clang では出ていない。
- MSVC の検証スクリプト実行時に「'vswhere.exe' is not recognized」という表示が出たが、ビルドとテストは完了し終了コードは 0 だった。表示の出所は調べていない。

### 計測値（MSVC x64 Release、i9-10900K。時間は 5 回中央値の参考値、許容値 1e−10）

memory は workspace と前処理の保持容量の和（PCG は求解ごとに作業配列を確保するため前処理のみ）。apply は演算子の適用回数（真残差の計算を含む）。

非対称（陰的輸送、64³、n = 262,144。速度は [−s, s] の一様乱数）

| 解法 | s = 2 反復 / apply / ms | s = 8 反復 / apply / ms | memory B |
|---|---|---|---|
| GMRES(10)+Jacobi | 45 / 51 / 706.53 | 86 / 96 / 1346.04 | 29,361,336 |
| GMRES(30)+Jacobi | 44 / 47 / 1072.87 | 78 / 82 / 1998.51 | 71,311,576 |
| BiCGSTAB+Jacobi | 24 / 50 / 333.91 | 47 / 96 / 643.31 | 14,680,064 |
| GMRES(10)+ILU(0) | 14 / 17 / 283.10 | 24 / 28 / 484.93 | 60,425,408 |
| BiCGSTAB+ILU(0) | 8 / 18 / 181.49 | 13 / 28 / 287.09 | 45,744,136 |

ILU(0) の分解は 14.26 ms（保持 33,161,224 B）、CSR の組み立て（探査 7 回）は 287 ms。

前処理の効果（3D Poisson 64³、n = 262,144、PCG）

| 係数 | CG | PCG(Jacobi) | PCG(IC(0)) |
|---|---|---|---|
| 一様 | 273 反復 / 1785.72 ms | 273 / 1786.22 | 94 / 957.15 |
| 異方性（z 方向 1e−2） | 469 / 3067.53 | 469 / 3051.28 | 140 / 1408.81 |
| 高コントラスト（1 と 1e4） | 3144 / 20460.09 | 796 / 5151.37 | 315 / 3176.87 |

IC(0) の分解は 16.52〜17.36 ms（保持 18,895,064 B）。一様・異方性では対角が定数のため Jacobi の反復数は CG と同じだった。

対称不定値（合成の疎 KKT、Poisson 64³ + 拘束 4,096 行、n = 266,240）

| 解法 | 反復 / apply / ms | memory B | 状態 |
|---|---|---|---|
| PCG(ブロック対角) | 1 / 4 / 24.14 | 2,129,920 | Breakdown |
| GMRES(10)+ブロック対角 | 138 / 153 / 2081.35 | 29,820,088 | Converged |
| GMRES(30)+ブロック対角 | 109 / 114 / 2754.71 | 72,425,688 | Converged |
| BiCGSTAB+ブロック対角 | 108 / 218 / 1456.43 | 14,909,440 | Converged |
| MINRES（前処理なし） | 373 / 375 / 1904.21 | 12,779,520 | Converged |
| MINRES+ブロック対角 | 101 / 104 / 524.58 | 14,909,440 | Converged |
| MINRES+ブロック IC(0) | 55 / 58 / 497.47 | 31,707,352 | Converged |
| GMRES(30)+ブロック IC(0) | 56 / 59 / 1647.41 | 89,223,600 | Converged |

32³ の全行と Debug の値は `AdvancedCandidatesBenchmarks` の出力で得られる。warm 求解の割当は workspace を持つ解法（GMRES、BiCGSTAB、MINRES）ですべて 0 回、既存 PCG は 4 回。

Linux（Xeon 2.30GHz、g++ `-O2 -DNDEBUG`）の全規模計測では、54 行中 50 行の反復数・適用回数が MSVC と同じで、4 行が異なった（BiCGSTAB+ブロック対角 K32: 121 / 112、同 K64: 128 / 108、CG P64 高コントラスト: 3189 / 3144、PCG(IC(0)) P64 高コントラスト: 314 / 315。Linux / MSVC の順）。差の原因は調べていない。IC(0) の保持容量（`capacity` から計算）も異なった（Linux 18,874,376 B）。この差の原因も調べていない。

### 計測から読める事実と未検証・残課題

- 非対称の輸送では、BiCGSTAB+Jacobi は GMRES(10)+Jacobi と適用回数がほぼ同じで、時間は約半分、memory は 1/2 だった（64³）。ILU(0) はどちらの解法でも反復と時間を減らしたが、保持容量は増えた。
- KKT では既存 PCG が 1 反復で Breakdown になった。MINRES+ブロック前処理の時間は GMRES(10) の約 1/4 だった。
- KKT は合成問題で、Raven に疎な対称不定値系の呼出元はない（固定次元 KKT は dense LU）。輸送の ILU(0) も、計測のために組み立てた CSR を使っている（`ImplicitGridTransportOperator` は CSR を公開しない）。実際の利用箇所への導入は本範囲外で、行っていない。
- 新規テスト・計測はどの vcxproj にも含まれず CI では実行されない。Foundation プロジェクト全体の MSBuild はローカルで実行していない。
- 時間は 1 台・5 回中央値で、ばらつきは計測していない。ILU(0)/IC(0) の三角解法は逐次処理で、並列化は行っていない。
- IC(0) は一般の SPD 行列では失敗し得る（対角シフトなどの対策は未実装）。ILU(0) はピボット選択を行わない。

## 13. AC04〜AC07 Implementation Record（LSQR/LSMR、Lanczos/Arnoldi）

2026-12-16 実装。基準 SHA `d6d5e87`。実装コミット: AC04 `759dbb9`、AC05 `5ed3b2e`、AC06 `82cdc59`、AC07 `65dd60c`。

### 追加・変更したもの

- AC04: `Root/Tests/AdvancedCandidatesSpectralBenchmarks.cpp`（Math のみ）。長方形最小二乗は 3D 格子の前進差分の勾配作用素 G（行 3·w²·(w − 1)、列 w³、列ランク落ち 1）と雑音入りの b、減衰 λ = 0 と 0.1。基準は正規方程式 (GᵀG + λ²I)·x = Gᵀb への既存 MatrixFree CG。固有値は 3D Poisson（対称）と 3D の定数係数上流移流＋拡散（非対称、1 次元三重対角 Toeplitz の Kronecker 和）で、いずれも解析解があります。基準は冪乗法（計測ファイル内の実装）と、既存 CG による逆反復です。問題の乱数は mt19937 の出力から直接作り、標準ライブラリの分布の実装差を避けました。
- AC05: `SparseMatrix::ApplyTranspose`（既存の `Apply`・`GetDiagonal` は変更なし）、`Math/Numerical/LinearAlgebra/KrylovLeastSquares.h/.inl`（`MatrixFreeTransposeOperator`、`LeastSquaresOptions`、`LeastSquaresSolveResult`、`LsqrWorkspace`・`LsmrWorkspace`、`SolveMatrixFreeLSQR`、`SolveMatrixFreeLSMR`）。停止条件は SOL の atol・btol と同じ式で、漸化式の推定が満たしたら x から ‖b − A·x‖ と ‖Aᵀ(b − A·x) − λ²Δx‖ を直接計算し、満たさなければ反復を続けます（再始動しない。λ > 0 では x からの再始動が元の問題と一致しないため）。λ は初期値からの補正量 Δx に掛かります（SciPy の x0 と同じ）。条件数上限（conlim）と前処理は実装していません。
- AC06: `KrylovEigenSupport.h/.inl`（`KrylovEigenResult`、決定的な開始ベクトル、修正 Gram-Schmidt 2 回、基底の行ブロック変換）、`LanczosEigenSolver.h/.inl`（`LanczosTarget`、`LanczosOptions`、`LanczosWorkspace`、`SolveLanczosEigen`）。完全再直交化、thick restart（保持 k + (m − k)/2 本）、射影行列は巡回 Jacobi 法。不変部分空間では新しい方向を補います。
- AC07: `ArnoldiEigenSolver.h/.inl`（`ArnoldiTarget`、`ArnoldiOptions`、`ArnoldiWorkspace`、`SolveArnoldiEigen`）。完全再直交化、implicit restart（不要な Ritz 値を実の単シフト / 共役対の Francis 二重シフトとして適用）、Hessenberg 行列の固有値は Francis の二重シフト QR 法、Ritz ベクトルは複素の逆反復。共役対は保持側・シフト側で分けません。
- 判定はすべて終了時に A を直接適用した真の残差です（Lanczos / Arnoldi は ‖A·y − θ·y‖ / scale、scale は反復中に得た ‖A·v‖ と |Ritz 値| の最大）。
- テスト: `Root/Tests/AdvancedCandidatesLeastSquaresTests.cpp`、`Root/Tests/AdvancedCandidatesEigenTests.cpp`。登録: `Raven.Foundation.Items.props`、`Raven.Foundation.vcxproj.filters`、`structure.txt`、`scripts/audit-advanced-numerical-includes.py`、`scripts/test-windows-advanced-numerical.ps1`（計測は Debug で `--quick`）。
- 既存の `MatrixFreeSolver`、`GmresSolver`、`BiCGStabSolver`、`MinresSolver`、`IncompleteFactorization`、Physics の線形ソルバーは変更していません。

### 契約上の制限（実装して確認した事実）

- 1 本の開始ベクトルの Krylov 空間は、重複した固有空間のうち開始ベクトルの成分の方向しか含みません（厳密算術）。6³ の 3D Poisson で最小 4 個を求めると、最初の実装・テストでは三重固有値 λ(1,1,2) が 1 回だけ現れ、重複を除いた小さい方から 4 個が返りました。8³ で基底 40 本の場合は、丸め誤差で重複の 2 回目以降も現れました。このためテスト・計測は「i 番目の値が重複を除いた i 番目と重複を数えた i 番目の間にある」ことを判定し、ヘッダーにこの制限を記載しました。重複を数えた k 個を保証するには block 版が必要で、対象外です。
- Arnoldi の非正規な演算子（上流移流＋拡散）では、残差 1e−8 に対し 32³ の固有値と解析解の差が 1e−6 程度でした（下表）。残差の判定は固有値の精度を保証しません。

### 検証結果

| 環境 | 構成 | 結果 |
|---|---|---|
| Linux g++ 13.3.0 | `-O0`、`-O2 -DNDEBUG`、`-O1 -fsanitize=address,undefined` | AC05〜AC07 テストと既存の AN01・AC01〜AC03 テストに合格。計測（`--quick` と全規模）の判定に合格 |
| Linux clang 18.1.3 | `-O0`、`-O2 -DNDEBUG` | 同上（計測は `--quick`） |
| Windows MSVC 19.51.36260 x64（i9-10900K） | Debug（`/Od /MTd`）、Release（`/O2 /DNDEBUG`）、`/W4` | commit `65dd60c` の新規 clone で、全テストと 3 種の計測（Debug は `--quick`）の判定に合格、終了コード 0（Debug 367 秒、Release 588 秒）。build.log のエラー 0、警告は既存 `Core/Containers/FlatHashMap.h(36)` の C4324（3 件）と、`AdvancedCandidatesSpectralBenchmarks.cpp(648)` の C4456（ローカル変数 `options` の隠蔽、1 件） |
| include 監査 | `--cxx g++` / `clang++` | 合格。新規ヘッダー 4 件（KrylovLeastSquares、KrylovEigenSupport、LanczosEigenSolver、ArnoldiEigenSolver）を含む 9 件が単独コンパイル可、Math に Physics の include なし、登録漏れなし |

- C4456 は変数名の変更（`lanczosOptions`）で解消する修正を後続コミットに入れた。この修正後の MSVC での再実行はしていない（Linux g++ `-Wshadow=local`・clang `-Wshadow` で警告がなく、計測の判定に合格することを確認した）。
- MSVC Release の 32³ 計測では、反復数・適用回数・解析解との差・状態は Linux と全行同じだった。workspace の保持容量は Lanczos m = 40（Linux 11,393,488 B / MSVC 11,131,336 B）と Arnoldi m = 40（12,231,800 / 11,969,648 B）で異なった（`capacity` から計算しており、差の原因は調べていない）。MSVC の時間（i9-10900K）は、例えば LSQR λ = 0 が 193.65 ms、Lanczos m = 20 最大が 1123.18 ms、Arnoldi m = 20 最大が 1025.87 ms、冪乗法（Poisson）が 4242.06 ms だった。
- MSVC の検証スクリプト実行時に「'vswhere.exe' is not recognized」という表示が出た（AC03 と同じ）。ビルドとテストは完了し終了コードは 0 だった。

- 検出力の確認（一時的な改変で、コミットしていない）: LSQR の ρ̄ の符号反転で 21 項目、θ の 1e−6 相対誤差で 19 項目、λ の回転の省略で 4 項目が失敗。LSMR の h̄ 係数の符号反転で 21 項目、ζ̄ を 0.999 倍で 20 項目、λ の省略で 4 項目が失敗。LSQR の ψ（減衰付き残差推定の項）の省略では失敗しなかった（推定にしか使わず、終了判定は真の値で行うため）。Lanczos の直交化を 1 回にすると 6 項目、残差推定の行の取り違えで 1 項目、再始動時の残差ベクトルの複写の省略で 13 項目、Jacobi 回転の符号反転で 17 項目が失敗。β を 0.5 倍（推定のみ）では失敗しなかった。Arnoldi の Hessenberg 回転の 1e−6 相対誤差で 20 項目、再始動の f⁺ の第 2 項の省略で 20 項目、2 × 2 判別式の符号反転で 13 項目、部分対角の分離閾値を 1e−4 に緩めると 3 項目、Francis の第 1 列の 1e−3 相対誤差で 2 項目、シフトの符号反転（単・二重）で各 3 項目が失敗。再始動後の再直交化係数の H への加算の省略、逆反復の行交換の省略、特例シフトの変更では失敗しなかった（特例シフトを通る問題をテストに含めていない）。

### 計測値（Linux、Xeon 2.30GHz、g++ 13.3.0 `-O2 -DNDEBUG`。時間は 5 回中央値の参考値）

iter は CG・LSQR・LSMR が反復数、冪乗法・逆反復が反復数、Lanczos・Arnoldi が再始動回数です。apply は演算子の適用回数（最小二乗は A と Aᵀ の合計、終了時の真の値の計算を含む）。memory は workspace の保持容量（既存 CG と冪乗法は 0）。

長方形最小二乗（勾配作用素 32³、行 95,232、列 32,768、許容値 1e−10）

| 解法 | λ = 0 iter / apply / ms | λ = 0.1 iter / apply / ms | memory B | CG 解との相対差（λ = 0 / 0.1） |
|---|---|---|---|---|
| CG（正規方程式） | 191 / 386 / 287.83 | 177 / 358 / 273.58 | 0 | − |
| LSQR | 187 / 378 / 208.33 | 153 / 310 / 234.38 | 2,572,288 | 1.71e−11 / 1.25e−9 |
| LSMR | 185 / 374 / 190.76 | 148 / 300 / 231.19 | 2,834,432 | 7.63e−11 / 6.30e−9 |

固有値（32³、n = 32,768、6 個、残差の許容値 1e−8）

| 問題・解法 | iter / apply / ms | memory B | 解析解との差 / scale |
|---|---|---|---|
| Poisson 最大: 冪乗法（1 個） | 5603 / 5603 / 3462.60 | 0 | 4.29e−14 |
| Poisson 最小: 逆反復 + CG（1 個） | 20 / 1784 / 2307.54 | 0 | 1.14e−14 |
| Poisson 最大: Lanczos m = 20 / 40 | 38 / 292 / 1434.25、11 / 233 / 1843.40 | 5,818,216、11,393,488 | 2.67e−15、2.37e−15 |
| Poisson 最小: Lanczos m = 20 / 40 | 37 / 285 / 1412.22、11 / 233 / 1785.47 | 同上 | 5.47e−16、3.80e−16 |
| 移流拡散 最大絶対値: 冪乗法（1 個） | 5633 / 5633 / 3511.52 | 0 | 5.48e−8 |
| 移流拡散 最大絶対値: Arnoldi m = 20 / 40 | 36 / 261 / 1303.07、12 / 242 / 1937.12 | 6,617,788、12,231,800 | 1.05e−6、8.70e−7 |
| 移流拡散 最小実部: Arnoldi m = 20 / 40 | 33 / 246 / 1268.88、12 / 244 / 1937.69 | 同上 | 1.18e−6、1.82e−6 |

warm 求解の割当は workspace を持つ解法（LSQR、LSMR、Lanczos、Arnoldi）ですべて 0 回です。16³ の行と Debug の値は `AdvancedCandidatesSpectralBenchmarks` の出力で得られます。

### 計測から読める事実と未検証・残課題

- 勾配作用素の最小二乗では、LSQR / LSMR は CG（正規方程式）と同程度の適用回数で、時間は短く（32³ で 0.66〜0.86 倍）、解の相対差は 1e−8 以下でした。CG も正規方程式の行列は作らず G と Gᵀ を毎回適用しています。時間差の原因はプロファイルしておらず、確認していません。
- Lanczos / Arnoldi は冪乗法より適用回数が 1/19〜1/24 で、時間は 0.4〜0.55 倍でした。基底 40 本は 20 本より適用回数が少ない一方で時間は長くなりました。完全再直交化の費用は O(n·m²) ですが、時間の内訳はプロファイルしておらず確認していません。
- 新規の解法には Raven 内の呼出元がありません（需要の確認は本範囲外）。新規テスト・計測はどの vcxproj にも含まれず CI では実行されません。Foundation プロジェクト全体の MSBuild はローカルで実行していません。
- 前処理付き LSQR / LSMR、conlim、block Lanczos、shift-invert、一般化固有値問題、Krylov-Schur は未実装です。
