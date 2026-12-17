#pragma once

#include "Raven/Math/Numerical/Optimization/LargeScaleOptimization.h"

#include <span>
#include <vector>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct NewtonCgAccess;
}

// line search 型 Newton-CG の設定です。
// m_MaxForcing は内側 CG の強制項 ηₖ = min(m_MaxForcing, √‖∇fₖ‖₂) の上限で、[0, 1) 以外は InvalidInput です。
// 既定値 0.5 は Nocedal & Wright, Algorithm 7.1 の値です。小さくするほど内側 CG を厳密に解き、Hessian 作用の回数が増えます。
template<std::floating_point T>
struct NewtonCgOptions
{
    LargeScaleOptimizationOptions<T> m_Base{};
    T m_MaxForcing = T(0.5);
};

// Newton-CG の作業領域です。次元 n に対し、現在の勾配、探索方向（内側 CG の近似解 z）、内側 CG の残差 r・方向 d・Hessian 作用 H·d、
// 直線探索の試行点と試行点の勾配の 7·n 要素を保持します。
// 呼出側で保持して再利用すると、同じか小さい n の 2 回目以降の最小化で割当が発生しません。
// 1 つの workspace を複数の最小化で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class NewtonCgWorkspace
{
public:
    // 次元 size に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::NewtonCgAccess<T>;

    std::vector<T> m_Gradient;       // 現在点の ∇f
    std::vector<T> m_Step;           // 内側 CG の近似解 z（外側の探索方向 p になります）
    std::vector<T> m_Residual;       // 内側 CG の残差 r = H·z + ∇f
    std::vector<T> m_CgDirection;    // 内側 CG の方向 d
    std::vector<T> m_Product;        // H·d
    std::vector<T> m_Trial;          // 直線探索の試行点 x + α·p
    std::vector<T> m_TrialGradient;  // 試行点の ∇f
};

// line search 型 Newton-CG（truncated Newton）で min f(x) を求めます（Nocedal & Wright, Algorithm 7.1）。
// solution は初期値を受け取り、終了時に最後に受理した点を返します。Hessian は格納せず、hessian.Apply による作用だけを使います。
// - 内側 CG: ∇²f·p = −∇f を z = 0 から解き、‖r‖₂ <= ηₖ‖∇f‖₂ で打ち切ります（反復上限は n）。
// - 負曲率: 内側 CG の方向 d で dᵀ∇²f·d <= 0 を検出した場合、1 反復目なら p = −∇f、それ以降はそれまでの z を p とします。
//   Hessian の修正（正則化）は行いません。鞍点では勾配が 0 なので、そこで Converged になり得ます（1 次の停留条件）。
// - globalization: Armijo 後退直線探索（既存 ArmijoLineSearch と同じ c₁ = 1e−4、縮小 0.5、初期刻み 1、評価上限 60）。
//   試行点の目的値が非有限なら「減少しなかった」として刻みを縮めます。p が降下方向でない場合は LineSearchFailed です。
// 停止条件は ‖∇f‖₂ <= m_Tolerance です。m_HessianProducts は Apply の呼出回数、m_Evaluations は Evaluate の呼出回数です。
template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian>
[[nodiscard]] LargeScaleOptimizationResult<T> MinimizeNewtonCG(
    const TObjective& objective, const THessian& hessian, std::span<T> solution,
    NewtonCgWorkspace<T>& workspace, const NewtonCgOptions<T>& options = {});

// 前処理付き（変数 scaling 付き）line search 型 Newton-CG です（Phase 3 Advanced Candidates、LA03）。
// MinimizeNewtonCG の内側 CG を前処理付き CG（M は対称正定値、preconditioner.Apply が M⁻¹ の作用）に置き換えます。
// - 内側: z = 0、r = ∇f、y = M⁻¹r、d = −y から、α = rᵀy / dᵀHd、β = r₊ᵀy₊ / rᵀy、d ← −y₊ + βd。
//   打ち切りは MinimizeNewtonCG と同じく前処理前の残差の 2 ノルムで ‖r‖₂ <= ηₖ‖∇f‖₂ です。
// - 負曲率: 1 反復目なら p = −M⁻¹∇f（前処理付きの最急降下方向）、それ以降はそれまでの z を p とします。
// - 直線探索、停止条件、workspace（7·n、追加の作業領域なし）は MinimizeNewtonCG と同じです。
//   前処理後の残差は内側 CG の間だけ試行点用の配列に置きます。
// - 前処理の Apply が false、rᵀM⁻¹r <= 0（M が正定値でない）は EvaluationFailure、結果が非有限なら NonFinite です。
//   前処理の呼出回数は結果に含みません（呼出側で数えてください）。
template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian, DynamicPreconditioner<T> TPreconditioner>
[[nodiscard]] LargeScaleOptimizationResult<T> MinimizePreconditionedNewtonCG(
    const TObjective& objective, const THessian& hessian, const TPreconditioner& preconditioner, std::span<T> solution,
    NewtonCgWorkspace<T>& workspace, const NewtonCgOptions<T>& options = {});
}

#include "Raven/Math/Numerical/Optimization/NewtonCG.inl"
