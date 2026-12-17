#pragma once

#include "Raven/Math/Numerical/Optimization/TrustRegionNewtonCG.h"

#include <span>
#include <vector>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct PreconditionedTrustRegionAccess;
}

// 前処理付き trust region Newton-CG の作業領域です（Phase 3 Advanced Candidates、LA02）。
// 次元 n に対し、現在の勾配、内側 CG の近似解 z・残差 r・前処理後の残差 M⁻¹r・方向 d・Hessian 作用 H·d、
// 試行点と試行点の勾配の 8·n 要素を保持します（LA01 の TrustRegionWorkspace の 7·n に M⁻¹r の 1 配列を加えた構成）。
// 呼出側で保持して再利用すると、同じか小さい n の 2 回目以降の最小化で割当が発生しません。
// 1 つの workspace を複数の最小化で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class PreconditionedTrustRegionWorkspace
{
public:
    // 次元 size に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::PreconditionedTrustRegionAccess<T>;

    std::vector<T> m_Gradient;       // 現在点の ∇f
    std::vector<T> m_Step;           // 内側 CG の近似解 z（外側の試行刻み p になります）
    std::vector<T> m_Residual;       // 内側 CG の残差 r = H·z + ∇f（二次モデルの勾配）
    std::vector<T> m_Preconditioned; // 前処理後の残差 y = M⁻¹r
    std::vector<T> m_CgDirection;    // 内側 CG の方向 d
    std::vector<T> m_Product;        // H·d
    std::vector<T> m_Trial;          // 試行点 x + p
    std::vector<T> m_TrialGradient;  // 試行点の ∇f
};

// 前処理付き trust region 型 Newton-CG で min f(x) を求めます。
// 前処理 M（対称正定値）を preconditioner.Apply で M⁻¹ の作用として受け取り、信頼領域を M ノルム ‖p‖_M = √(pᵀMp) <= Δ で取ります。
// M = I（恒等の前処理）では LA01 の MinimizeTrustRegionNewtonCG と同じ反復になります（丸めの順序だけが異なります）。
// - 内側（前処理付き Steihaug-CG）: z = 0、r = ∇f、y = M⁻¹r、d = −y から、α = rᵀy / dᵀHd、z ← z + αd、r ← r + αHd、
//   β = r₊ᵀy₊ / rᵀy、d ← −y₊ + βd（Gould, Lucidi, Roma, Toint, SIAM J. Optim. 9(2), 1999, Algorithm 4.1）。
//   境界の判定に使う ‖z‖²_M・zᵀMd・‖d‖²_M は、M を作用させずに漸化式で更新します（同論文 (5.11)〜(5.13)）。
//   打ち切り（強制項）は LA01 と同じく前処理前の残差の 2 ノルムで ‖r‖₂ <= ηₖ‖∇f‖₂、反復上限は n です。
//   負曲率・境界越えの扱いは LA01 と同じで、M ノルムの境界 ‖z + τd‖_M = Δ に乗る τ を取ります。
// - 外側（Nocedal & Wright, Algorithm 4.1）: LA01 と同じ規則です。Δ を縮める時の ‖p‖ は M ノルムです。
// - 前処理は外側反復ごとに x に依存して変わってかまいません（同じ x・同じ residual には同じ結果を返す前提です）。
//   内側 CG の途中では同じ x で呼びます。
// - 前処理の Apply が false を返した場合、または rᵀM⁻¹r <= 0（r ≠ 0。M が正定値でない）の場合は EvaluationFailure、
//   M⁻¹r が非有限なら NonFinite です（LargeScaleOptimizationStatus に前処理専用の値がないため、既存の値を使います）。
// - 半径の下限は LA01 と同じ ε·max(1, ‖x‖₂) で Δ と比べます。Δ は M ノルムの量なので、M のスケールが 1 から大きく離れる場合は
//   この下限の意味が変わります。加えて、棄却した試行点 x + p が x と全成分で等しい場合（刻みが丸めで消えた場合）も
//   LineSearchFailed で終えます。
// 停止条件は ‖∇f‖₂ <= m_Tolerance です。m_Iterations は受理した更新の回数で、受理しなかった試行は m_Evaluations に含まれます。
// 前処理の呼出回数は結果に含みません（呼出側で数えてください）。
template<std::floating_point T, DynamicObjective<T> TObjective, DynamicHessianProduct<T> THessian, DynamicPreconditioner<T> TPreconditioner>
[[nodiscard]] LargeScaleOptimizationResult<T> MinimizePreconditionedTrustRegionNewtonCG(
    const TObjective& objective, const THessian& hessian, const TPreconditioner& preconditioner, std::span<T> solution,
    PreconditionedTrustRegionWorkspace<T>& workspace, const TrustRegionOptions<T>& options = {});
}

#include "Raven/Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.inl"
