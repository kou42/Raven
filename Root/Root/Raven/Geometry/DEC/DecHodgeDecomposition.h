#pragma once
#include "Raven/Geometry/DEC/DecHodgeStar.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include <span>
#include <vector>

// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA05: 1-form の離散 Hodge 分解（Application）です。
// 計画は roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA05、記録は Raven_DEC_Roadmap.md §18 です。
//
// 1-form ω（辺ごとの値）を、⋆1 で重み付けした内積 ⟨a, b⟩⋆1 = Σ_e a_e ⋆1_e b_e について互いに直交する 3 成分
//   ω = d0 α + δ2 β + h
// に分けます（exact、coexact、harmonic）。δ2 = ⋆1⁻¹ d1ᵀ ⋆2 は DA04 の BuildCodifferential2 と同じ定義です。
// - α（0-form、頂点数）は d0ᵀ ⋆1 d0 α = d0ᵀ ⋆1 ω を解きます。
// - β（2-form、面数）は γ = ⋆2 β について d1 ⋆1⁻¹ d1ᵀ γ = d1 ω を解き、β = γ / ⋆2 とします。
// - h = ω − d0 α − δ2 β です。d1 h = 0 と d0ᵀ ⋆1 h = 0 を満たします（求解の許容誤差の範囲で）。
// d1 d0 = 0 なので、d0 α と δ2 β は α・β の値によらず ⋆1 内積で直交します。
//
// 求解: どちらの系も対称半正定値で、零空間は連結成分ごとの定数です
// （d0ᵀ ⋆1 d0 は辺でつながった頂点の成分ごと。d1 ⋆1⁻¹ d1ᵀ は境界辺を持たない、内部辺でつながった面の成分ごと）。
// 右辺を成分ごとに和 0 へ射影して整合させ、零空間を除かずに既存の Jacobi 前処理付き CG（math::SolveMatrixFreePCG）で解きます。
// 開始時の計測（Roadmap §18）で、1 つの未知数を固定した系より反復が少なく、MINRES と同程度だったためです。
// 解は成分ごとに定数を加えて和 0 に正規化します（α は Σ α = 0、β は境界のない成分で Σ β = 0）。辺を持たない孤立頂点の α は 0 です。
// 境界のあるメッシュでは、境界条件を選ばず上の離散の式をそのまま使います（h は ker d1 ∩ ker d0ᵀ⋆1 の元）。
//
// ⋆0 は使いません（circumcentric の ⋆0 が負でも結果は変わりません。長さと値は検査しません）。
// ⋆1 ≤ 0 の辺は DA04 と同じく失敗です（⋆1 の逆数を使うため。2026-12-18 ユーザー決定）。
namespace Raven::geometry
{
struct DecHodgeDecompositionResult
{
    // d0 α（辺数）。
    std::vector<double> m_Exact;
    // δ2 β（辺数）。
    std::vector<double> m_Coexact;
    // h = ω − d0 α − δ2 β（辺数）。
    std::vector<double> m_Harmonic;
    // α（頂点数）と β（面数）。
    std::vector<double> m_ExactPotential;
    std::vector<double> m_CoexactPotential;
    // 2 つの系の PCG の結果。未知数がない（辺または面がない）場合は Converged、反復 0 回、残差 0 です。
    // 収束しないこと（反復上限など）は失敗ではなく、ここで返します（各成分には最後の有限な反復値による値が入ります）。
    math::MatrixFreeResult<double> m_ExactSolve;
    math::MatrixFreeResult<double> m_CoexactSolve;
};

// 失敗（入力は変更しません）:
// - InvalidArgument: ω・⋆1・⋆2 の長さが複体と合わない（m_Element は NoElement）。⋆2 ≤ 0 の面（m_Element は最小の面番号）。
// - NonFiniteInput: ω・⋆1・⋆2 の非有限値（m_Element は NoElement）。
// - DegenerateElement: ⋆1 ≤ 0 の辺（m_Element は最小の辺番号）。
// - CapacityExceeded: CSR の組立に失敗した場合（上の検査を通った入力では起きない想定）。
// 検査順は、長さ → 非有限 → ⋆1 → ⋆2 です。
[[nodiscard]] GeometryResult<DecHodgeDecompositionResult> ComputeDecHodgeDecomposition(
    const DecComplex2D& complex, const DecHodgeStar2D& star, std::span<const double> oneForm,
    const math::IterativeSolveOptions<double>& options = {});
}
