#pragma once

#include "Raven/Math/Numerical/Optimization/LargeScaleOptimization.h"

#include <span>
#include <vector>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct TrustRegionAccess;
}

// trust region 型 Newton-CG の設定です（Phase 3 Advanced Candidates、LA01）。
// - m_InitialRadius: 初期の信頼半径 Δ₀（2 ノルム）。0 < Δ₀ <= m_MaxRadius で有限でなければ InvalidInput です。
//   刻みの大きさの上限なので、変数のスケールに合わせて呼出側が設定してください。
// - m_MaxRadius: 信頼半径の上限 Δ̂（有限値）。
// - m_AcceptanceRatio: 試行点を受理する実減少／予測減少の比 η（Nocedal & Wright, Algorithm 4.1 の η ∈ [0, ¼)）。範囲外は InvalidInput です。
// - m_MaxForcing: 内側 CG の強制項 ηₖ = min(m_MaxForcing, √‖∇fₖ‖₂) の上限（LO03 の NewtonCgOptions と同じ意味、[0, 1)）。
template<std::floating_point T>
struct TrustRegionOptions
{
    LargeScaleOptimizationOptions<T> m_Base{};
    T m_InitialRadius = T(1);
    T m_MaxRadius = T(1e10);
    T m_AcceptanceRatio = T(1e-4);
    T m_MaxForcing = T(0.5);
};

// trust region Newton-CG の作業領域です。次元 n に対し、現在の勾配、内側 CG の近似解 z・残差 r・方向 d・Hessian 作用 H·d、
// 試行点と試行点の勾配の 7·n 要素を保持します（NewtonCgWorkspace と同じ構成）。
// 呼出側で保持して再利用すると、同じか小さい n の 2 回目以降の最小化で割当が発生しません。
// 1 つの workspace を複数の最小化で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class TrustRegionWorkspace
{
public:
    // 次元 size に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::TrustRegionAccess<T>;

    std::vector<T> m_Gradient;       // 現在点の ∇f
    std::vector<T> m_Step;           // 内側 CG の近似解 z（外側の試行刻み p になります）
    std::vector<T> m_Residual;       // 内側 CG の残差 r = H·z + ∇f（二次モデルの勾配）
    std::vector<T> m_CgDirection;    // 内側 CG の方向 d
    std::vector<T> m_Product;        // H·d
    std::vector<T> m_Trial;          // 試行点 x + p
    std::vector<T> m_TrialGradient;  // 試行点の ∇f
};

// trust region 型 Newton-CG で min f(x) を求めます。
// solution は初期値を受け取り、終了時に最後に受理した点を返します。Hessian は格納せず、hessian.Apply による作用だけを使います。
// - 内側（Steihaug-CG、Nocedal & Wright, Algorithm 7.2）: 二次モデル m(p) = f + ∇fᵀp + ½pᵀ∇²f·p を ‖p‖₂ <= Δ の範囲で
//   z = 0 から CG で最小化し、‖r‖₂ <= ηₖ‖∇f‖₂ で打ち切ります（反復上限は n）。
//   負または零の曲率 dᵀ∇²f·d <= 0 を検出した場合、および z が境界を越える場合は、z + τd が境界 ‖p‖ = Δ に乗る τ を取ります
//   （負曲率では 2 つの解のうちモデル値の小さい方）。負曲率の回数は m_NegativeCurvatureSteps に数えます。
// - 外側（Algorithm 4.1）: ρ = (f(x) − f(x + p)) / (m(0) − m(p)) で、ρ < ¼ なら Δ ← ¼‖p‖、ρ > ¾ かつ p が境界上なら
//   Δ ← min(2Δ, Δ̂)。ρ > η なら x + p を受理します。試行点の目的値が非有限なら受理せず半径を縮めます。
//   予測減少 m(0) − m(p) は内側 CG の量から更新し、Hessian 作用を追加しません。
// - 半径が ε·max(1, ‖x‖₂) を下回っても受理できない場合は LineSearchFailed を返します（受理できる刻みが見つからない終了として、
//   LO02・LO03 の直線探索の失敗と同じ値を使います）。
// 停止条件は ‖∇f‖₂ <= m_Tolerance です。m_Iterations は受理した更新の回数で、受理しなかった試行は m_Evaluations に含まれます。
template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian>
[[nodiscard]] LargeScaleOptimizationResult<T> MinimizeTrustRegionNewtonCG(
    const TObjective& objective, const THessian& hessian, std::span<T> solution,
    TrustRegionWorkspace<T>& workspace, const TrustRegionOptions<T>& options = {});
}

#include "Raven/Math/Numerical/Optimization/TrustRegionNewtonCG.inl"
