#pragma once
#include "Raven/Geometry/DEC/DecHodgeStar.h"

// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA04: 対角 Hodge star による codifferential と
// 1-form の Hodge Laplacian です。計画は roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA04、
// 記録は Raven_DEC_Roadmap.md §17 です。
//
// 定義（2 次元の三角形曲面、⋆ は DecHodgeStar2D の対角成分）:
// - δ1 = ⋆0⁻¹ d0ᵀ ⋆1（1-form → 0-form、頂点数 × 辺数）
// - δ2 = ⋆1⁻¹ d1ᵀ ⋆2（2-form → 1-form、辺数 × 面数）
// - Δ1 = d0 δ1 + δ2 d1（1-form の Hodge Laplacian、辺数 × 辺数。一般に非対称）
// - ⋆1 Δ1 = ⋆1 d0 ⋆0⁻¹ d0ᵀ ⋆1 + d1ᵀ ⋆2 d1（Δ1 の弱形式。対称・正半定値）
// 符号は、Δ0 = δ1 d0 = ⋆0⁻¹ d0ᵀ ⋆1 d0 が −Δ（正半定値）になる向きです（BuildDecLaplacian0 と同じ）。
// ⟨d u, w⟩⋆ = ⟨u, δ w⟩⋆（⋆ で重み付けした内積での随伴）が成り立ち、Δ1 d0 = d0 Δ0 です。
// 閉曲面では Δ1 の核の次元は 1 次の Betti 数（調和 1-form の数）です。
//
// 逆数の扱い（2026-12-18 ユーザー決定: ⋆1 ≤ 0 は失敗）:
// - ⋆1 の逆数を使う δ2・Δ1 は、⋆1 ≤ 0 の辺があると失敗します。cotan の ⋆1 は鈍角・直角の三角形で 0 以下になり得ます
//   （DecHodgeStar2D::m_NonPositiveStar1Count で事前に確認できます）。符号を変えたり絶対値を取ったりはしません。
// - ⋆0 の逆数を使う δ1・Δ1 は、辺を持つ頂点の ⋆0 ≤ 0 で失敗します（circumcentric の ⋆0 は負になり得ます）。
//   辺を持たない孤立頂点は d0ᵀ の行が空なので、⋆0 = 0 でも δ1 の行は空で、失敗にしません。
// 値が 0 になった成分は CSR に格納しません（SparseMatrix::FromCOO の規約）。
namespace Raven::geometry
{
struct DecHodgeLaplacian1
{
    // Δ1（辺数 × 辺数）。
    math::SparseMatrix<double> m_Laplacian;
    // ⋆1 Δ1（辺数 × 辺数、厳密に対称）。
    math::SparseMatrix<double> m_WeakLaplacian;
};

// 失敗（入力は変更しません）:
// - InvalidArgument: star の ⋆0・⋆1・⋆2 の長さが複体と合わない（m_Element は NoElement）。
//   辺を持つ頂点の ⋆0 ≤ 0（m_Element は頂点番号。δ1・Δ1 のみ）。
// - DegenerateElement: ⋆1 ≤ 0 の辺（m_Element は最小の辺番号。δ2・Δ1 のみ）。
// - NonFiniteInput: ⋆ に非有限値がある（m_Element は NoElement）。
// - CapacityExceeded: CSR の組立に失敗した場合（上の検査を通った入力では起きない想定）。
// Δ1 の検査順は、長さ → 非有限 → ⋆1 → ⋆0 です。
[[nodiscard]] GeometryResult<math::SparseMatrix<double>> BuildCodifferential1(const DecComplex2D& complex, const DecHodgeStar2D& star);
[[nodiscard]] GeometryResult<math::SparseMatrix<double>> BuildCodifferential2(const DecComplex2D& complex, const DecHodgeStar2D& star);
[[nodiscard]] GeometryResult<DecHodgeLaplacian1> BuildHodgeLaplacian1(const DecComplex2D& complex, const DecHodgeStar2D& star);
}
