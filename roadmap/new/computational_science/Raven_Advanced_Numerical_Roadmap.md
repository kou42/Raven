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
