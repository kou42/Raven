#pragma once
#include "Raven/Geometry/DEC/DecComplex.h"
#include "Raven/Math/MathVector.h"
#include <cstdint>
#include <span>
#include <vector>

// Computational Science ロードマップ Phase 4（DEC）DE02: 三角形曲面の対角 Hodge star と 0-form の DEC Laplacian です。
// 設計の正は roadmap/new/computational_science/Raven_DEC_DE00_Baseline.md §5 です。
//
// 値（既存 Math/DifferentialGeometry/TriangleMesh.h の DifferentialTriangleMesh と同じ離散化）:
// - ⋆0（頂点）: 頂点に接する三角形の面積 / 3 の和（barycentric の双対面積。DifferentialTriangleMesh::GetMassDiagonal と同じ）。
//   孤立頂点は 0 です。
// - ⋆1（辺）: 辺を含む各三角形について、辺の対角 θ の cot θ / 2 を足した値。内部辺は (cot α + cot β) / 2、境界辺は cot α / 2。
//   これにより d0ᵀ ⋆1 d0 は DifferentialTriangleMesh::GetStiffness（cotangent 剛性、連続系の −Δ の弱形式）と同じ行列になります。
// - ⋆2（面）: 1 / 面積。
// - 鈍角三角形では ⋆1 が 0 以下になり得ます（内部辺で α + β ≥ π のとき）。このとき ⋆1 は正定値ではありませんが、失敗にはせず
//   件数と最初の辺を記録します。d0ᵀ ⋆1 d0 は P1 有限要素の剛性と同じで、⋆1 の符号によらず正半定値です。
// - 長さ・面積の単位は頂点座標の単位です（⋆0 は長さ²、⋆1 は無次元、⋆2 は長さ⁻²）。
// - circumcentric の双対面積や Whitney/Galerkin の質量行列は Advanced Candidates で、ここでは扱いません。
namespace Raven::geometry
{
struct DecHodgeStar2D
{
    // 長さは順に頂点数・辺数・面数です。
    std::vector<double> m_Star0;
    std::vector<double> m_Star1;
    std::vector<double> m_Star2;
    // ⋆1 が 0 以下の辺の数と、その最小の辺番号（なければ無効値）。
    std::uint32_t m_NonPositiveStar1Count = 0;
    EdgeIndex m_FirstNonPositiveStar1;
};

// 失敗（入力は変更しません）:
// - InvalidArgument: positions の個数が頂点数と異なる（m_Element は NoElement）、三角形以外の面（m_Element は面番号）。
// - NonFiniteInput: 非有限の座標（m_Element は頂点番号）。
// - DegenerateElement: 面積が 0、または辺長に比べて丸め誤差に近い面（m_Element は面番号）。判定は
//   DifferentialTriangleMesh::Build と同じ（最長辺で正規化した外積の長さ ≤ 8ε）です。巨大な cot を作らないためです。
[[nodiscard]] GeometryResult<DecHodgeStar2D> BuildDiagonalHodgeStar(const DecComplex2D& complex,
                                                                    std::span<const math::DVec3> positions);

// 0-form の DEC Laplacian L = d0ᵀ ⋆1 d0（頂点数 × 頂点数、対称）。L·1 = 0 で、−Δ の弱形式（質量 ⋆0 を掛けた形）です。
// 失敗: star.m_Star1 の長さが辺数と異なる場合 InvalidArgument、⋆1 に非有限値がある場合 NonFiniteInput（m_Element はどちらも NoElement）。
// 値が 0 の成分は CSR に格納しません（SparseMatrix::FromCOO の規約）。
[[nodiscard]] GeometryResult<math::SparseMatrix<double>> BuildDecLaplacian0(const DecComplex2D& complex,
                                                                           const DecHodgeStar2D& star);
}
