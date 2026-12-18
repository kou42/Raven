#pragma once
#include "Raven/Geometry/DEC/DecComplex.h"
#include "Raven/Math/MathVector.h"
#include <span>

// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA03: 三角形曲面の Whitney/Galerkin 質量行列です。
// 計画は roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA03、記録は Raven_DEC_Roadmap.md §16 です。
//
// 定義（重心座標 λ を使う Whitney 形式。PyDEC（Bell, Hirani）Definition 8.6 と同じ形）:
// - 0-form: 頂点 v の基底は λ_v（区分一次の P1 基底）。M0[v, w] = ∫ λ_v λ_w（P1 有限要素の一致質量行列）。
//   三角形ごとに 面積 / 6（v = w）、面積 / 12（v ≠ w）。行和は 面積 / 3 の和で、BuildDiagonalHodgeStar の ⋆0 に等しくなります。
// - 1-form: 辺 e（DecComplex2D の向き origin → target）の基底は W_e = λ_origin ∇λ_target − λ_target ∇λ_origin。
//   M1[e, f] = ∫ W_e · W_f（辺を共有する三角形ごとの和）。∫_e W_e = 1 で、DecComplex2D::GetD0 と同じ符号規約です。
// - 交換性 d W = W d（PyDEC §9）により ∇λ_v = Σ_e d0[e, v] W_e なので、d0ᵀ M1 d0 は P1 の剛性行列
//   （DifferentialTriangleMesh::GetStiffness、d0ᵀ ⋆1 d0）と同じ行列になります（DA03 のテストで照合）。
// - 対角 Hodge star と違い M0・M1 は非対角の疎行列（対称正定値）で、逆作用には線形解法が要ります。
//   M0 の非零は頂点と隣接頂点、M1 の非零は辺と同じ三角形に属する辺です。
// - 長さ・面積の単位は頂点座標の単位です（M0 は長さ²、M1 は無次元。⋆0・⋆1 と同じ次元）。
// - 2-form の質量（1 / 面積の対角）は ⋆2（BuildDiagonalHodgeStar）と同じなので、ここでは作りません。
namespace Raven::geometry
{
struct DecWhitneyMass2D
{
    // 頂点数 × 頂点数。
    math::SparseMatrix<double> m_Mass0;
    // 辺数 × 辺数。
    math::SparseMatrix<double> m_Mass1;
};

// 失敗（入力は変更しません。条件と値は BuildDiagonalHodgeStar と同じです）:
// - InvalidArgument: positions の個数が頂点数と異なる（m_Element は NoElement）、三角形以外の面（m_Element は面番号）。
// - NonFiniteInput: 非有限の座標（m_Element は頂点番号）。
// - DegenerateElement: 面積が 0、または辺長に比べて丸め誤差に近い面（m_Element は面番号）。
// - CapacityExceeded: CSR の組立（SparseMatrix::FromCOO）に失敗した場合（上の検査を通った入力では起きない想定）。
// 孤立頂点の M0 の行・列は空です。値が 0 になった成分は CSR に格納しません（FromCOO の規約）。
[[nodiscard]] GeometryResult<DecWhitneyMass2D> BuildWhitneyMass(const DecComplex2D& complex, std::span<const math::DVec3> positions);
}
