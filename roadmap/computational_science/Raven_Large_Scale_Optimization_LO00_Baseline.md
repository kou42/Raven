# LO00 — Large Scale Optimization Design Baseline

2026-12-16 / LO00 設計（文書のみ）。製品実装・コンパイル未実施。
基準 SHA: `4a39057403f413a5902f27534252b08a69e5d70b`。
関連: [Large Scale Optimization Roadmap](Raven_Large_Scale_Optimization_Roadmap.md)、[Master](Raven_Computational_Science_Roadmap.md)、[AN00 Baseline](Raven_Advanced_Numerical_AN00_Baseline.md)。

## 1. 決定事項

C++23、Raven::math、Math/Numerical/Optimization。次元は実行時に決まり、変数・勾配・方向は `std::span<T>` / `std::span<const T>` で受け渡す（Phase 2 の matrix-free 解法と同じ形）。既存の固定次元 API（GradientOptimizer.h、LineSearch.h、LeastSquaresOptimizer.h、Constraint.h、AutoDifferentiation.h）と `IterativeStatus` のシグネチャ・挙動は変更しない。テンプレートは .h/.inl。Math は Physics・Geometry に依存しない。作業領域は呼出側が再利用できる workspace とし、warm 実行で割当 0 回を目標とする（Phase 2 の AC 系と同じ計測方法）。

## 2. 評価関数の契約

以下は設計上の宣言であり、コンパイル済みコードではない。名称は LO02 で確定する。

```cpp
// 目的値と勾配を同じ評価で返す（CVT の EvaluateCvt2D のようにセル構築を共有する利用側に合わせる）。
// false を返した場合は評価失敗。gradient は x と同じ長さで、x と重ならない。
template<class TObjective, class T>
concept DynamicObjective = std::floating_point<T> &&
    requires(const TObjective& objective, std::span<const T> x, T& value, std::span<T> gradient)
    {
        { objective.GetSize() } -> std::convertible_to<std::size_t>;
        { objective.Evaluate(x, value, gradient) } -> std::convertible_to<bool>;
    };

// Newton-CG 用の Hessian·v。x は直前に Evaluate した点。false は評価失敗。
template<class THessian, class T>
concept DynamicHessianProduct = std::floating_point<T> &&
    requires(const THessian& hessian, std::span<const T> x, std::span<const T> direction, std::span<T> product)
    {
        { hessian.Apply(x, direction, product) } -> std::convertible_to<bool>;
    };
```

評価関数は同期的に呼び、保持しない。並行呼出はしない。

## 3. 状態と結果

既存 `IterativeStatus` には評価関数の失敗を表す値がないため、新規の状態型を置く（既存列挙は変更しない）。

| 状態 | 条件 |
|---|---|
| Converged | ‖∇f‖₂ ≤ tolerance（既存 `OptimizationResult` と同じ勾配 2 ノルム） |
| IterationLimit | 反復上限に達した |
| InvalidInput | 寸法不一致、x と勾配の重なり、非有限の初期値、非有限または負の許容値、History = 0 |
| EvaluationFailure | Evaluate / Apply が false を返した |
| NonFinite | 目的値・勾配・Hessian 作用が非有限 |
| LineSearchFailed | 直線探索が上限内に条件を満たす刻みを見つけられない |

結果は目的値、勾配ノルム、反復数、目的関数評価回数、Hessian 作用回数、状態を持つ。解は呼出側の `span<T>` に書き、失敗時は最後に受理した点を残す（既存 `OptimizationResult` の「最良（最後に受理した）点」と同じ）。

## 4. アルゴリズム契約

| 項目 | L-BFGS（LO02） | Newton-CG（LO03） |
|---|---|---|
| 方向 | 二重ループ再帰、H₀ = (sᵀy / yᵀy)·I。History は実行時値 | Hessian 作用による truncated CG で (∇²f)·p = −∇f を近似的に解く |
| 曲率 | sᵀy ≤ ε·‖s‖₂·‖y‖₂ なら更新を捨てる（既存の固定次元 `LBFGS` と同じ。LO02 で §8 の固定次元版との一致を優先して確定。当初案は `OptimizeCvt2D` と同じ「最小正規化数以下」） | CG 中に dᵀHd ≤ 0 を検出したら停止（LO03 で ε = 0 に確定。当初案は dᵀHd ≤ ε·‖d‖²）。1 反復目なら −∇f、それ以降はそれまでの近似解を方向とする（Nocedal & Wright, Algorithm 7.1） |
| 正則化 | なし | Hessian の修正は行わない（負曲率は上記で処理） |
| 内部停止 | — | 強制項 ηₖ = min(η_max, √‖∇f‖)（η_max は `NewtonCgOptions::m_MaxForcing`、既定 0.5、[0, 1)）、‖r‖ ≤ ηₖ‖∇f‖ で打ち切り。内部反復上限は次元 n |
| globalization | 強 Wolfe 直線探索（既存 `WolfeLineSearch` と同じ c₁ = 1e−4、c₂ = 0.9、上限 60） | Armijo 後退直線探索（既存 `ArmijoLineSearch` と同じ c₁ = 1e−4、縮小 0.5、上限 60）。初期刻み 1 |
| 評価回数 | 直線探索の試行ごとに Evaluate 1 回 | 同上。Hessian 作用は CG 1 反復ごとに 1 回 |

trust region（Steihaug-CG）は Advanced Candidates とし、LO03 は line search 型に限る。

## 5. 計算量とメモリ

L-BFGS の workspace は 2·History·n（s, y）+ History（ρ, α）+ 3n（方向、試行点、試行勾配）要素程度。Newton-CG は CG 用に 4n（r, d, Hd, p）+ 試行点・試行勾配 2n 要素程度。n = 10⁶、double、History = 8 で L-BFGS の (s, y) は約 128 MB。正確な保持容量は LO01・LO02 の計測で記録する。

## 6. LO01 計測（解法を追加しない）

Root/Tests/LargeScaleOptimizationBenchmarks.cpp。Math と Geometry の既存公開 API だけを使う。

| 参照問題 | 内容 | 記録 |
|---|---|---|
| 拡張 Rosenbrock | Σ[100(x₂ᵢ − x₂ᵢ₋₁²)² + (1 − x₂ᵢ₋₁)²]、既知解 x = 1。N = 2, 8, 32（固定次元 API） | 既存 `LBFGS<8>`、`BFGS`、`NewtonMinimize` の反復・関数・勾配評価回数、時間 |
| 3D Poisson 二次エネルギー | ½xᵀAx − bᵀx（A は既存 CSR の 7 点 Laplacian、Phase 2 の計測と同じ組立） | 既存 CG の反復数を基準として記録（最適化側の基準値） |
| HVP | 小規模 N で `AutoHessianVectorProduct`（N 回評価）と勾配の前進差分（勾配 2 回）を `AutoHessian`·v と比較 | 評価回数、最大誤差 |
| CVT | `OptimizeCvt2D` の Lloyd / LBFGS（既存 GeometrySamplingBenchmarks.cpp:59 と同じ入力） | 反復数、`EvaluateCvt2D` 回数、目的値、勾配ノルム、時間 |

## 7. ファイル計画（後続段階のみ）

- LO01: Root/Tests/LargeScaleOptimizationBenchmarks.cpp
- LO02: Math/Numerical/Optimization/LargeScaleOptimization.h（concept・状態・結果）、DynamicLbfgs.h/.inl、Root/Tests/LargeScaleOptimizationLbfgsTests.cpp
- LO03: Math/Numerical/Optimization/NewtonCG.h/.inl、Root/Tests/LargeScaleOptimizationNewtonCgTests.cpp
- LO04: Root/Tests/LargeScaleOptimizationCvtTests.cpp、scripts/test-windows-large-scale-optimization.ps1、scripts/audit-large-scale-optimization-includes.py
- Math のヘッダーは Root/Root/Raven.Foundation.Items.props と Raven.Foundation.vcxproj.filters に登録し、structure.txt を同期する。LO00 ではこれらを変更しない。ファイル名は各段階の開始時に再確認する。

## 8. 検証計画

- LO02: 固定次元 `LBFGS<History>` と同一問題・同一 History で反復列と最終値が一致（許容値は LO02 開始時に固定）、強凸二次関数の既知解、拡張 Rosenbrock（n = 10³）、零勾配の初期値、InvalidInput 各種、評価失敗・非有限の注入、反復上限、float と double、warm 割当 0 回。
- LO03: 強凸二次関数で 1 Newton 反復（CG が厳密に解く次元）、非凸関数（例: 鞍点近傍）で負曲率検出と降下、強制項による内部反復数、HVP 失敗注入、固定次元 `NewtonMinimize` と同一問題で最終値の一致、warm 割当 0 回。
- LO04: CVT で `EvaluateCvt2D` を `DynamicObjective` に包み、既存 `OptimizeCvt2D` LBFGS と同じ初期点から目的値・勾配ノルムを比較。Newton-CG の Hessian 作用は勾配の前進差分で与え、その差分刻みを記録。既存 Geometry Sampling テストの回帰、MSVC x64 Debug/Release、Linux g++/clang、include 解析。

## 9. LO00 完了記録

2026-12-16 ユーザーが着手を承認。Application の CVT 採用は本書の PR レビューで確定する。LO01 以降は未着手で別途開始承認を要する。文書のみのためビルド・テストは対象外。API のコンパイル適合性、収束性、性能は未検証。
