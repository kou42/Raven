#pragma once
#include "Raven/Math/Numerical/Optimization/LineSearch.h"
namespace Raven::math
{
// 勾配を使う多変数最小化 min f(x)（f: ℝᴺ → ℝ）です。
// f は DenseVector<T,N> を受け取り T を、gradient は DenseVector<T,N>（∇f）を返す callable とします。
// 停止条件は共通で ‖∇f‖₂ <= tolerance です（ProjectedGradient のみ射影勾配のノルム）。
// 直線探索が失敗した場合は LineSearchFailed、f や ∇f が非有限になった場合は NonFinite を返します。
// いずれも凸でない関数では局所最小値（または停留点）を返します。

// 最急降下法です。方向 -∇f に Armijo 後退直線探索を行います。初期刻みは前回受理した刻みの2倍（初回は1）です。
// 条件数 κ の二次関数で収束率は ((κ-1)/(κ+1))² 程度と遅いため、主に比較・検証用途です。
template<class F, class G, std::floating_point T, std::size_t N>
[[nodiscard]] OptimizationResult<T, N> GradientDescent(F&& f, G&& gradient, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 10000);

// Newton 法です。hessian は ∇²f（DenseMatrix<T,N>）を返します。
// 方向は (H + τI)·p = -∇f の解で、H が正定値でない場合は Cholesky 分解が成功するまで τ を増やします
// （Nocedal & Wright, Algorithm 3.3）。これにより p は常に降下方向になり、鞍点へ引き寄せられません。
// 刻みは Armijo 後退直線探索で選び、解の近傍では刻み1を受理して二次収束します。
template<class F, class G, class H, std::floating_point T, std::size_t N>
[[nodiscard]] OptimizationResult<T, N> NewtonMinimize(F&& f, G&& gradient, H&& hessian, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 200);

// BFGS 準 Newton 法です。逆 Hessian 近似 Hₖ（N×N）を保持し、強 Wolfe 直線探索で sᵀy > 0 を保って正定値性を維持します。
// 初回反復後に H₀ = (sᵀy / yᵀy)·I とスケーリングします。sᵀy が丸め誤差程度に小さい場合は更新を省略します。
template<class F, class G, std::floating_point T, std::size_t N>
[[nodiscard]] OptimizationResult<T, N> BFGS(F&& f, G&& gradient, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 1000);

// 記憶制限 BFGS（L-BFGS）です。直近 History 組の (s, y) だけを固定長配列のリングバッファに保持し、
// 二重ループ再帰で Hₖ·∇f を O(History·N) で計算します。N×N 行列を保持しないため大きな N に向きます。動的確保は行いません。
template<std::size_t History, class F, class G, std::floating_point T, std::size_t N>
requires (History >= 1)
[[nodiscard]] OptimizationResult<T, N> LBFGS(F&& f, G&& gradient, const DenseVector<T, N>& x, T tolerance, std::size_t limit = 1000);

// 箱型制約 lower <= x <= upper の下での射影勾配法です。
// 試行点 P(x - α∇f)（P は成分ごとのクランプ）に対し、f(P) <= f(x) + c₁·∇fᵀ(P - x) を満たすまで α を半分にします。
// 停止条件は射影勾配 ‖P(x - ∇f) - x‖₂ <= tolerance です（KKT 条件の残差に相当します）。
// lower[i] > upper[i] や非有限の境界は InvalidArgument です。初期点は内部で箱へ射影します。
template<class F, class G, std::floating_point T, std::size_t N>
[[nodiscard]] OptimizationResult<T, N> ProjectedGradient(F&& f, G&& gradient, const DenseVector<T, N>& x, const DenseVector<T, N>& lower, const DenseVector<T, N>& upper, T tolerance, std::size_t limit = 10000);
}
#include "Raven/Math/Numerical/Optimization/GradientOptimizer.inl"
