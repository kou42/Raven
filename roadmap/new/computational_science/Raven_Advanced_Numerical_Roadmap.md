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

各マイルストーンは個別の開始承認を要する（AGENTS.md 1.1）。

## 6. Advanced Candidates

Master Phase 2 の選択指針表（MINRES、BiCGSTAB、LSQR/LSMR、Lanczos/Arnoldi）と ILU/IC は、需要と検証根拠を得てから別途承認する。flexible GMRES（反復ごとに変わる前処理）、左前処理、block GMRES、混合精度は初期対象外。

## 7. Verification / Completion Criteria

Master の CS-S06 に従う。独立参照は固定次元 LU による直接解。真残差は終了時に b − A·x を直接計算する。閾値は事前に固定し、失敗を隠すために緩めない。固定 seed の行列、compiler、構成、コマンドを記録する。AN00〜AN03 の承認済み範囲と一つの Application が検証されれば Phase 2 完了とする。Advanced Candidates の全実装は不要。

## 8. AN00 Record

2026-12-15 ユーザー承認。AN01 は別途開始承認を要する。文書のみで、ビルド・テストは対象外。API のコンパイル適合性、収束性、性能は未検証。
