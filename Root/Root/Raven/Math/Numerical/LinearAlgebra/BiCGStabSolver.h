#pragma once

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"

#include <span>
#include <vector>

namespace Raven::math
{
namespace detail
{
template<std::floating_point T>
struct BiCGStabAccess;
}

// BiCGSTAB の作業領域です。寸法 n のベクトル 6 本（残差、影の残差、探索方向、A·p̂、A·ŝ、前処理の出力）を保持します。
// GMRES(m) の (m + 1)·n と異なり反復数や restart に依存しない固定量で、非対称・メモリ制約の場合の候補になります。
// 呼出側で保持して再利用すると、同じか小さい寸法の 2 回目以降の求解で割当が発生しません。
// 1 つの workspace を複数の求解で同時に使うことは禁止です（内部配列を上書きするため）。
template<std::floating_point T>
class BiCGStabWorkspace
{
public:
    // 寸法 size に必要な容量を確保します。既に容量があれば割当しません。
    void Reserve(std::size_t size);
    [[nodiscard]] std::size_t GetStorageBytes() const;

private:
    friend struct detail::BiCGStabAccess<T>;

    std::vector<T> m_Residual;       // r。Krylov 漸化式の残差 r と、途中の s = r − α·v を兼ねます。
    std::vector<T> m_Shadow;         // r̂。影の残差（開始・再始動時の真残差の複製）です。
    std::vector<T> m_Direction;      // p
    std::vector<T> m_Product;        // v = A·M⁻¹·p
    std::vector<T> m_Stabilizer;     // t = A·M⁻¹·s
    std::vector<T> m_Conditioned;    // M⁻¹ を掛けたベクトル（p̂ または ŝ）と、更新後の解の候補を兼ねます。
};

// 前処理なしの BiCGSTAB（van der Vorst 1992）で A·x = b を解きます。A の対称性は要求しません。
// 停止基準・結果型・失敗状態は既存 MatrixFree CG/PCG・GMRES と同じです（終了時に b − A·x を直接計算した相対真残差、
// b = 0 は絶対残差）。1 反復は (ρ, α) の更新 1 回で、通常は演算子適用 2 回（A·p̂ と A·ŝ）です。
// solution の初期値から開始し、最後の有限な反復値を格納します。rhs と solution は別領域です。
// 漸化式の残差が許容値に達したら真残差を測り、未達なら現在の x から影の残差を取り直して再始動します。
// ρ = (r̂, r) = 0、(r̂, v) = 0、A·ŝ = 0、ω = 0 は Breakdown です（最後の有限な反復値の真残差を報告します）。
template<std::floating_point T, MatrixFreeOperator<T> TOperator>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreeBiCGSTAB(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    BiCGStabWorkspace<T>& workspace, const IterativeSolveOptions<T>& options = {});

// 右前処理付き BiCGSTAB です。A·M⁻¹·u = b を解き x = M⁻¹·u とするため、漸化式の残差と終了時の真残差は
// 同じ前処理なしの量 b − A·x を指します（GMRES の右前処理と同じ扱い）。
// preconditioner(r, z) は z に M⁻¹·r を書き、失敗を false で返します。M⁻¹ は反復中に変わらない線形写像が前提です。
template<std::floating_point T, MatrixFreeOperator<T> TOperator, class TPreconditioner>
[[nodiscard]] MatrixFreeResult<T> SolveMatrixFreePreconditionedBiCGSTAB(
    const TOperator& op, std::span<const T> rhs, std::span<T> solution,
    const TPreconditioner& preconditioner,
    BiCGStabWorkspace<T>& workspace, const IterativeSolveOptions<T>& options = {});
}

#include "Raven/Math/Numerical/LinearAlgebra/BiCGStabSolver.inl"
