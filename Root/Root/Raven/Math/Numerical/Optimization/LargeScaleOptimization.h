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

// 終了理由です。既存 IterativeStatus には評価関数の失敗を表す値がないため、別の列挙にしています。
enum class LargeScaleOptimizationStatus
{
    // ‖∇f‖₂ <= tolerance で終了しました。
    Converged,
    // 反復上限に達しました。解には最後に受理した点が入っています。
    IterationLimit,
    // 寸法不一致、空の問題、非有限の初期値、非有限または負の許容値、履歴数 0 などの引数違反です。解は変更しません。
    InvalidInput,
    // Evaluate が false を返しました。解には最後に受理した点が入っています。
    EvaluationFailure,
    // 受理した点の目的値または勾配が非有限です（初期点を含みます）。
    NonFinite,
    // 直線探索が上限内に条件を満たす刻みを見つけられませんでした（降下方向でない場合を含みます）。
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
    // Hessian 作用の呼出回数です（Newton-CG 用。L-BFGS では常に 0）。
    std::size_t m_HessianProducts = 0;
};
}
