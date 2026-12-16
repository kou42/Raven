#pragma once

#include "Raven/Math/Numerical/Optimization/LargeScaleOptimization.h"

#include <span>
#include <vector>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct LbfgsAccess;
}

// 動的次元 L-BFGS の設定です。m_History は保持する (s, y) の組の数で、0 は InvalidInput です。
template<std::floating_point T>
struct LbfgsOptions
{
    LargeScaleOptimizationOptions<T> m_Base{};
    std::size_t m_History = 8;
};

// 動的次元 L-BFGS の作業領域です。次元 n、履歴数 m に対し、(s, y) の 2·m·n 要素、ρ と α の 2·m 要素、
// 現在の勾配・探索方向・直線探索の試行点・試行点の勾配の 4·n 要素を保持します。
// 呼出側で保持して再利用すると、同じか小さい n・m の 2 回目以降の最小化で割当が発生しません。
// 1 つの workspace を複数の最小化で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class LbfgsWorkspace
{
public:
    // 次元 size、履歴数 history に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size, std::size_t history);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::LbfgsAccess<T>;

    std::vector<T> m_Steps;            // s_k = x_{k+1} − x_k。履歴の組 i は [i·n, (i + 1)·n)。リングバッファです。
    std::vector<T> m_GradientChanges;  // y_k = ∇f_{k+1} − ∇f_k。並びは m_Steps と同じです。
    std::vector<T> m_Rho;              // ρ_k = 1 / (s_kᵀ y_k)
    std::vector<T> m_Alpha;            // 二重ループ再帰の α
    std::vector<T> m_Gradient;         // 現在点の ∇f
    std::vector<T> m_Direction;        // 探索方向 d = −H·∇f
    std::vector<T> m_Trial;            // 直線探索の試行点 x + α·d
    std::vector<T> m_TrialGradient;    // 試行点の ∇f
};

// 記憶制限 BFGS（L-BFGS）で min f(x) を求めます。solution は初期値を受け取り、終了時に最後に受理した点を返します。
// アルゴリズムは既存の固定次元 LBFGS<History>（GradientOptimizer.h）と同じです。
// - 二重ループ再帰で d = −H·∇f を求めます。初期行列は γI（γ = sᵀy / yᵀy、初回は 1）です。
// - 刻みは既存 WolfeLineSearch と同じ強 Wolfe 直線探索（c₁ = 1e−4、c₂ = 0.9、初期刻み 1、評価上限 60、区間拡大は 2 倍、zoom は二分法）で選びます。
// - sᵀy <= ε·‖s‖₂·‖y‖₂ の組は逆 Hessian 近似の正定値性を損なうため履歴に加えません。
// 停止条件は ‖∇f‖₂ <= m_Tolerance です。凸でない関数では局所最小値（または停留点）を返します。
// 目的関数の評価は 1 回の Evaluate で目的値と勾配の両方を得るため、m_Evaluations は既存 LBFGS の m_FunctionEvaluations と同じ数になります。
template<std::floating_point T, DynamicObjective<T> TObjective>
[[nodiscard]] LargeScaleOptimizationResult<T> MinimizeLBFGS(
    const TObjective& objective, std::span<T> solution,
    LbfgsWorkspace<T>& workspace, const LbfgsOptions<T>& options = {});
}

#include "Raven/Math/Numerical/Optimization/DynamicLbfgs.inl"
