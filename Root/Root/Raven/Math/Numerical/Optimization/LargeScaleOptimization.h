#pragma once

#include <cmath>
#include <concepts>
#include <cstddef>
#include <limits>
#include <span>

namespace Raven::math
{
// 動的次元（実行時に決まる次元 n）の無制約最小化 min f(x)（f: ℝⁿ → ℝ）の共通の契約です（Phase 3、LO00 Baseline §2・§3）。
// 既存の GradientOptimizer.h は DenseVector<T, N>（コンパイル時固定次元）なので、変数・勾配を std::span で受け渡す版をここで定義します。
// 既存の OptimizationResult / IterativeStatus は変更しません。

// 目的値と勾配を同じ評価で返す目的関数です。
// CVT（EvaluateCvt2D）のようにセル構築などの前処理を目的値と勾配で共有する利用側に合わせ、1 回の呼出で両方を返します。
// - GetSize は変数の次元 n です。
// - Evaluate(x, value, gradient) は value に f(x)、gradient に ∇f(x)（長さ n）を書きます。x と gradient は別領域です。
//   評価できない場合（定義域外、内部処理の失敗など）は false を返します。非有限値は true のまま返してもよく、解法側が NonFinite として扱います。
// 解法は Evaluate を同期的に呼び、目的関数を保持しません。並行呼出はしません。
template<class TObjective, class T>
concept DynamicObjective = std::floating_point<T> &&
    requires(const TObjective& objective, std::span<const T> x, T& value, std::span<T> gradient)
{
    { objective.GetSize() } -> std::convertible_to<std::size_t>;
    { objective.Evaluate(x, value, gradient) } -> std::convertible_to<bool>;
};

// Newton-CG 用の Hessian と方向の積 ∇²f(x)·direction です。
// - x は直前に Evaluate した点（現在の反復点）です。product は direction と同じ長さで、x・direction と別領域です。
// - 前進モード AD（AutoHessianVectorProduct）、勾配の差分、解析式など、作り方は呼出側が選びます。
//   計算できない場合は false を返します。非有限値は true のまま返してもよく、解法側が NonFinite として扱います。
template<class THessian, class T>
concept DynamicHessianProduct = std::floating_point<T> &&
    requires(const THessian& hessian, std::span<const T> x, std::span<const T> direction, std::span<T> product)
{
    { hessian.Apply(x, direction, product) } -> std::convertible_to<bool>;
};

// 前処理 M⁻¹·residual です。前処理付き trust region 型 Newton-CG（PreconditionedTrustRegionNewtonCG.h、LA02）と、
// 前処理付き L-BFGS・line search 型 Newton-CG（DynamicLbfgs.h・NewtonCG.h、LA03）で使います。
// - M は対称正定値の行列で、Apply は output に M⁻¹·residual を書きます。x は現在の反復点で、M は x に依存してかまいません
//   （外側反復ごとに対角を作り直す場合など）。同じ x と residual には同じ結果を返してください。
// - output は residual と同じ長さで、x・residual と別領域です。
//   計算できない場合は false を返します。非有限値は true のまま返してもよく、解法側が NonFinite として扱います。
template<class TPreconditioner, class T>
concept DynamicPreconditioner = std::floating_point<T> &&
    requires(const TPreconditioner& preconditioner, std::span<const T> x, std::span<const T> residual, std::span<T> output)
{
    { preconditioner.Apply(x, residual, output) } -> std::convertible_to<bool>;
};

namespace detail
{
// 前処理なしを表す内部用の型です（LA03）。L-BFGS・line search 型 Newton-CG の実装を前処理付き版と共有し、
// この型のときは if constexpr で前処理の呼出を除いて既存と同じ計算順にします。DynamicPreconditioner は満たしません。
struct NoPreconditioner
{
};
}

// 終了理由です。既存 IterativeStatus には評価関数の失敗を表す値がないため、別の列挙にしています。
enum class LargeScaleOptimizationStatus
{
    // ‖∇f‖₂ <= tolerance で終了しました。
    Converged,
    // 反復上限に達しました。解には最後に受理した点が入っています。
    IterationLimit,
    // 寸法不一致、空の問題、非有限の初期値、非有限または負の許容値、履歴数 0 などの引数違反です。解は変更しません。
    InvalidInput,
    // Evaluate（Newton-CG・trust region 型では Hessian 作用の Apply も）が false を返しました。解には最後に受理した点が入っています。
    // 前処理付きの解法（trust region 型、L-BFGS、line search 型 Newton-CG）では、前処理の Apply が false を返した場合と
    // M が正定値でないと判定した場合（rᵀM⁻¹r <= 0 など。各関数のコメントを参照）も含みます。
    EvaluationFailure,
    // 受理した点の目的値または勾配が非有限です（初期点を含みます）。Newton-CG では Hessian 作用の結果が非有限の場合も含みます。
    // 前処理付きの解法では前処理の結果が非有限の場合も含みます。
    NonFinite,
    // 直線探索が上限内に条件を満たす刻みを見つけられませんでした（降下方向でない場合を含みます）。
    // trust region 型（TrustRegionNewtonCG.h）では、信頼半径が下限を下回っても試行点を受理できなかった場合です。
    // 前処理付き trust region 型（PreconditionedTrustRegionNewtonCG.h）では、棄却した試行点が丸めで現在点と等しくなった場合も含みます。
    LineSearchFailed,
};

// 停止条件です。m_Tolerance は勾配の 2 ノルムに対する絶対許容値で、既存 OptimizationResult の m_GradientNorm と同じ量です。
// 既定値 √ε は double で約 1.5e−8、float で約 3.5e−4 です。問題のスケールに合わせて呼出側が設定してください。
template<std::floating_point T>
struct LargeScaleOptimizationOptions
{
    T m_Tolerance = std::sqrt(std::numeric_limits<T>::epsilon());
    std::size_t m_MaxIterations = 1000;
};

// 結果です。解そのものは呼出側の span に書きます（大きな n でコピーを避けるため）。
template<std::floating_point T>
struct LargeScaleOptimizationResult
{
    LargeScaleOptimizationStatus m_Status = LargeScaleOptimizationStatus::InvalidInput;
    // 最後に受理した点の f です。
    T m_Objective = std::numeric_limits<T>::infinity();
    // 最後に受理した点の ‖∇f‖₂ です。
    T m_GradientNorm = std::numeric_limits<T>::quiet_NaN();
    // 受理した更新の回数です（直線探索の試行は含みません）。
    std::size_t m_Iterations = 0;
    // Evaluate の呼出回数です（初期点と直線探索の全試行を含みます）。
    std::size_t m_Evaluations = 0;
    // Hessian 作用の呼出回数です（Newton-CG・trust region 型用。L-BFGS では常に 0）。
    std::size_t m_HessianProducts = 0;
    // 内側の CG で負または零の曲率 dᵀ∇²f·d <= 0 を検出して打ち切った外側反復の数です（Newton-CG・trust region 型用。L-BFGS では常に 0）。
    // trust region 型では棄却した試行の内側 CG も数えます。
    std::size_t m_NegativeCurvatureSteps = 0;
};
}

#include "Raven/Math/Numerical/Optimization/LargeScaleOptimization.inl"
