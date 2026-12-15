#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"

#include <span>
#include <vector>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct MinresAccess;
}

// MINRES の作業領域です。寸法 n のベクトル 6 本（Lanczos の 2 本の残差 r₁・r₂、前処理後の y、Lanczos ベクトル v、
// 解の更新方向 w の 2 世代）を保持します。短い漸化式のため反復数に依存しない固定量です。
// 呼出側で保持して再利用すると、同じか小さい寸法の 2 回目以降の求解で割当が発生しません。
// 1 つの workspace を複数の求解で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class MinresWorkspace
{
public:
    // 寸法 size に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::MinresAccess<T>;

    std::vector<T> m_First;     // r₁（1 つ前の Lanczos 残差）。真残差の計算にも使います。
    std::vector<T> m_Second;    // r₂（現在の Lanczos 残差）
    std::vector<T> m_Lanczos;   // y = M⁻¹·r₂、および A·v の一時領域
    std::vector<T> m_Vector;    // v（Lanczos ベクトル）と、更新後の解の候補を兼ねます。
    std::vector<T> m_Update;    // w（最新の更新方向）
    std::vector<T> m_Previous;  // 1 世代前の w
};

// 前処理なしの MINRES（Paige & Saunders 1975）で、対称（不定値を許す）な A·x = b を解きます。
// A の対称性は呼出側の前提で検査しません（非対称な A では収束も残差の単調減少も保証されません）。
// 停止基準・結果型・失敗状態は既存 MatrixFree CG/PCG・GMRES と同じです（終了時に b − A·x を直接計算した相対真残差、
// b = 0 は絶対残差）。1 反復は Lanczos 1 ステップ（演算子適用 1 回）です。
// solution の初期値から開始し、最後の有限な反復値を格納します。rhs と solution は別領域です。
// 漸化式の残差推定が許容値に達したら真残差を測り、未達なら現在の x から Lanczos を作り直して再始動します。
// Krylov 空間上で A が特異（Givens 回転の対角 γ = 0）な場合は Breakdown です。
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreeMINRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    MinresWorkspace<T>& workspace, const IterativeSolveOptions<T>& options = {});

// 前処理付き MINRES です。M は対称正定値（SPD）が必要で（Master Roadmap の選択指針「前処理は適切な SPD 契約」）、
// MINRES は M⁻¹ ノルムの残差 ‖b − A·x‖_{M⁻¹} を最小化します。終了時の判定はこれと異なる 2 ノルムの真残差で行います。
// preconditioner(r, z) は z に M⁻¹·r を書き、失敗を false で返します。M⁻¹ は反復中に変わらない線形写像が前提です。
// rᵀ·M⁻¹·r ≤ 0（r ≠ 0）は M が正定値でないとみなし、既存 PCG と同じく Breakdown を返します。
template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreePreconditionedMINRES(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    MinresWorkspace<T>& workspace, const IterativeSolveOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/MinresSolver.inl"
