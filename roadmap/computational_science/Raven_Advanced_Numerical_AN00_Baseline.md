# AN00 — Advanced Numerical Design Baseline

2026-12-15 / 設計承認済み（AN00 のみ）。製品実装・コンパイル未実施。
基準 SHA: `42dfc163c97d37f9ff72a25256639a41ee8f08db`。
関連: [Advanced Numerical Roadmap](Raven_Advanced_Numerical_Roadmap.md)、[Master](Raven_Computational_Science_Roadmap.md)。

## 1. 決定事項

C++23、Raven::math、Math/Numerical/LinearAlgebra。既存の `MatrixFreeOperator` concept、`MatrixFreeStatus`、`MatrixFreeResult<T>`、`IterativeSolveOptions<T>`、前処理 callable `(span<const T> input, span<T> output) -> bool` を再利用し、既存型・既存関数のシグネチャと挙動は変更しない。テンプレートは .h/.inl。Math は Physics に依存しない。Physics の `LinearSolver` 経路（CSV05 ADR の現状維持）は変更しない。

## 2. API 契約

以下は設計上の宣言であり、コンパイル済みコードではない。名称は AN01 で確定する。

```cpp
template<std::floating_point T>
struct GmresOptions
{
    IterativeSolveOptions<T> m_Base{};   // 許容値と最大反復数（Arnoldi 1 ステップ = 1 反復）
    std::size_t m_Restart = 30;          // 1 cycle の Krylov 次元 m。0 は InvalidInput
};

// 呼出側が再利用できる作業領域。同時共有は禁止。
template<std::floating_point T>
class GmresWorkspace
{
public:
    // size と restart に必要な容量を確保する。既に足りていれば割当しない。
    void Reserve(std::size_t size, std::size_t restart);
    [[nodiscard]] std::size_t GetStorageBytes() const;
private:
    std::vector<T> m_Basis;        // (m + 1) × n、Arnoldi 基底 V
    std::vector<T> m_Hessenberg;   // (m + 1) × m
    std::vector<T> m_Cosines;      // m
    std::vector<T> m_Sines;        // m
    std::vector<T> m_Rhs;          // m + 1、回転後の最小二乗右辺 g
    std::vector<T> m_Coefficients; // m
    std::vector<T> m_Temporary;    // n × 2（前処理後ベクトル、残差）
};

// 右前処理なし
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreeGMRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    GmresWorkspace<T>& workspace, const GmresOptions<T>& options = {});

// 右前処理あり。preconditioner(r, z) は z に M⁻¹·r を書き、失敗を false で返す。
template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreePreconditionedGMRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    GmresWorkspace<T>& workspace, const GmresOptions<T>& options = {});
```

workspace を取らない簡易 overload は AN01 で追加の要否を判断する。

## 3. アルゴリズム契約

| 項目 | 契約 |
|---|---|
| 形式 | restart 付き GMRES(m)。solution の初期値から開始し、各 cycle で r₀ = b − A·x を直接計算する |
| Arnoldi | Modified Gram-Schmidt。直交化後のノルムが直交化前の 1/√2 未満に減った場合だけ、同じ基底に対して MGS をもう 1 回行う（条件付き再直交化 1 回まで） |
| 最小二乗 | Givens 回転で上 Hessenberg を逐次上三角化し、|g_{j+1}| を残差推定値とする |
| 前処理 | 右前処理 A·M⁻¹·u = b、x = x₀ + M⁻¹·V·y。残差は前処理なしの b − A·x なので、推定値と真残差が同じ量を指す。左前処理・flexible は対象外 |
| 停止 | 収束判定は `IterativeSolveOptions` と同じ相対真残差 ‖b − A·x‖₂ / ‖b‖₂（b = 0 は絶対残差 ‖A·x‖₂）。推定値が許容値以下になった時点で cycle を終え、解を更新して真残差を測る。真残差が許容値を超えていれば反復上限まで restart する |
| happy breakdown | h_{j+1,j} が 0（ノルム ≤ 直交化前ノルム × ε の基準を AN01 で確定）の場合、その次元で解を更新し真残差を測る。収束していれば Converged、未収束なら restart |
| 反復数 | `m_Iterations` は全 cycle の Arnoldi ステップ総数。cycle 終端の解更新と真残差計算は数えない |
| 結果 | `m_RelativeResidual` は終了時に直接計算した真残差。solution には最後の有限な反復値を格納する |

## 4. 失敗契約

既存 `MatrixFreeStatus` の値だけを使う。

| 状況 | Status |
|---|---|
| 寸法不一致、rhs/solution の重なり、非有限入力、m_Restart = 0、非有限な許容値 | InvalidInput |
| op.Apply が false、または出力が非有限 | OperatorFailure |
| preconditioner が false、または出力が非有限 | PreconditionerFailure |
| Arnoldi・Givens・後退代入で非有限、または上三角の対角が 0 で happy breakdown でない | Breakdown |
| 反復上限で真残差が許容値を超える | IterationLimit |

失敗時の solution は最後の有限な反復値（既存 MatrixFree CG と同じ）。標準コンテナの割当例外は伝播する。

## 5. 計算量とメモリ

1 Arnoldi ステップあたり演算子適用 1 回（前処理ありは前処理 1 回を追加）と O(j·n) の直交化。cycle 終端で演算子適用 1 回（真残差）。workspace は概ね (m + 3)·n + (m + 1)·m + 4m 要素。m = 30、n = 10⁶、double で基底 V だけで約 248 MB（31 × 10⁶ × 8 バイト）を要するため、m の既定値と上限は AN03 の計測で再評価する。

## 6. Application（AN02）

Physics/Numerical/Transport に陰的輸送演算子を置く。対象は `I − dt·L` の Apply（matrix-free）で、L は既存 `ComputeClosedGridTransport` と同じ面ごとの上流重み・拡散係数・不透過外周の離散化。

- 既存 `ComputeClosedGridTransport`、`TransportSchemes`、`GridTemperatureField` は変更しない。
- 演算子は Math の `MatrixFreeOperator` を満たす（`GetSize`、`Apply`）。Physics の `LinearOperatorLike`（SPD 宣言を要求）には登録しない。
- 検証: 小規模格子で固定次元 LU による直接解と照合、閉領域での総量保存、小さな dt で陽的 1 ステップとの差が O(dt²)、陽的経路が `UnstableStep` を返す dt での求解、速度 0 の場合に対称（拡散のみ）となり PCG と一致。

## 7. ファイル計画（後続段階のみ）

- AN01: Math/Numerical/LinearAlgebra/GmresSolver.h/.inl、Root/Tests/AdvancedNumericalGmresTests.cpp
- AN02: Physics/Numerical/Transport/ImplicitGridTransportOperator.h/.cpp、Root/Tests/AdvancedNumericalTransportTests.cpp
- AN03: Root/Tests/AdvancedNumericalBenchmarks.cpp、scripts/test-windows-advanced-numerical.ps1
- Math のヘッダーは Root/Root/Raven.Foundation.Items.props と Raven.Foundation.vcxproj.filters、Physics の .h/.cpp は所有プロジェクトの items/filters に登録し、structure.txt を同期する。AN00 ではこれらを変更しない。

## 8. 検証計画

- AN01: 固定次元 LU 参照との一致（非対称、固定 seed）、SPD 行列で MatrixFree CG と同じ解、m = 1 と m ≥ n、restart 境界、happy breakdown（Krylov 次元 < n で厳密解）、零 RHS、初期値が既に解、非有限・寸法不一致・m = 0、演算子失敗と前処理失敗の注入、反復上限、基底の直交性 ‖VᵀV − I‖、float と double。新規テストは NDEBUG でも有効な明示判定を用いる。
- AN02: §6 の検証と既存 Thermal/Transport の自己テスト（`ThermalWorldSelfTests`）の回帰。
- AN03: MSVC x64 Debug/Release、Linux g++/clang、関連回帰、include 解析、反復数・時間・workspace・割当回数の分離計測。

## 9. AN00 完了記録

2026-12-15 ユーザー承認。§6 の Application（陰的上流移流＋拡散演算子）を含む設計範囲を文書化した。AN01 以降は未着手で別途開始承認を要する。文書のみのためビルド・テストは対象外。API のコンパイル適合性、収束性、性能は未検証。
