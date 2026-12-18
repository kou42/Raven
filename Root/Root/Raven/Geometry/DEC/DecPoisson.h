#pragma once
#include "Raven/Geometry/DEC/DecHodgeStar.h"
#include "Raven/Geometry/DEC/DecHodgeStar3D.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include <cstdint>
#include <span>
#include <vector>

// Computational Science ロードマップ Phase 4（DEC）DE03: 曲面上の Dirichlet Poisson 問題（Application）です。
// 設計の正は roadmap/new/computational_science/Raven_DEC_DE00_Baseline.md §6 です。
//
// 解く問題: 0-form u について
//   (d0ᵀ ⋆1 d0 u)_i = ⋆0_i · f_i   （Dirichlet でない頂点 i）
//   u_i = g_i                      （Dirichlet 頂点 i）
// 連続系の −Δu = f, u|Γ = g を、頂点の双対面積で積分した形です（Laplacian の符号は −Δ を正半定値にする向き）。
// Dirichlet 頂点の列を右辺へ移して消去し、残りの頂点の系を CSR で組み、既存の Jacobi 前処理付き CG
// （math::SolveMatrixFreePCG）で解きます。この系は、Dirichlet 頂点を含まない連結成分がなければ対称正定値です
// （d0ᵀ ⋆1 d0 は P1 有限要素の剛性と同じで、零空間は連結成分ごとの定数）。
namespace Raven::geometry
{
struct DecPoissonResult
{
    // 頂点ごとの解。Dirichlet 頂点には g の値をそのまま入れます。
    // m_Solve.m_Status が Converged でない場合も、Dirichlet でない頂点には PCG の最後の有限な反復値が入ります
    // （収束した解と区別するには m_Solve を確認してください）。
    std::vector<double> m_Solution;
    // Dirichlet でない頂点の系についての PCG の結果。そのような頂点がない場合は Converged、反復 0 回、残差 0 です。
    math::MatrixFreeResult<double> m_Solve;
    // Dirichlet でない頂点の数（PCG で解いた系の次元）。
    std::uint32_t m_UnknownCount = 0;
};

// 入力:
// - source: 頂点ごとの f（頂点数）。Dirichlet 頂点の値は使いません。
// - dirichletVertices / dirichletValues: Dirichlet 頂点の番号と g（同じ長さ）。
// 失敗（入力は変更しません）:
// - InvalidArgument: source・⋆0・⋆1 の長さが複体と合わない、または dirichletValues の長さが dirichletVertices と異なる
//   （m_Element は NoElement）。Dirichlet 頂点を含まない連結成分がある（孤立頂点を含む。m_Element はその成分の最小頂点番号）。
//   消去後の系の対角に正でない値がある（Jacobi 前処理を作れない。上の検査を通った入力では起きない想定。m_Element は NoElement）。
// - IndexOutOfRange: 頂点数以上の Dirichlet 頂点（m_Element は dirichletVertices の添字）。
// - DuplicateElement: 同じ Dirichlet 頂点が 2 回以上（m_Element は 2 回目の dirichletVertices の添字）。
// - NonFiniteInput: source・dirichletValues・⋆0・⋆1 の非有限値（m_Element は NoElement）。
// PCG が収束しないこと（反復上限など）は失敗ではなく、m_Solve.m_Status で返します。
[[nodiscard]] GeometryResult<DecPoissonResult> SolveDecDirichletPoisson(
    const DecComplex2D& complex, const DecHodgeStar2D& star, std::span<const double> source,
    std::span<const std::uint32_t> dirichletVertices, std::span<const double> dirichletValues,
    const math::IterativeSolveOptions<double>& options = {});

// DA07（roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA07、記録は Raven_DEC_Roadmap.md §20）:
// 四面体複体での同じ問題（体積の Dirichlet Poisson）です。式・入力・失敗・結果は上の 2 次元版と同じで、⋆0 は双対体積
// （BuildDiagonalHodgeStar3D の体積 / 4）、⋆1 は P1 剛性と一致する cot 重みです。d0ᵀ ⋆1 d0 は四面体の P1 剛性と同じなので、
// Dirichlet 頂点を含まない連結成分がなければ対称正定値です（⋆1 が 0 以下の辺があっても）。実装は 2 次元版と共有しています。
[[nodiscard]] GeometryResult<DecPoissonResult> SolveDecDirichletPoisson(
    const DecComplex3D& complex, const DecHodgeStar3D& star, std::span<const double> source,
    std::span<const std::uint32_t> dirichletVertices, std::span<const double> dirichletValues,
    const math::IterativeSolveOptions<double>& options = {});
}
