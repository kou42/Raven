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
// - ⋆1 の (cot α + cot β) / 2 は、circumcentric の双対辺長 / 辺長と同じ値です（三角形ごとに、外心から辺の中点までの
//   符号付き距離が 辺長 · cot(対角) / 2）。barycentric なのは ⋆0 だけです。
// - DA01: ⋆0 を circumcentric の双対面積に置き換えた構成は BuildCircumcentricHodgeStar（下）です。
// - DA02: ⋆1 を barycentric の双対辺に置き換えた構成は BuildBarycentricHodgeStar（下）です。
//   Whitney/Galerkin の質量行列は Advanced Candidates（DA03）で、ここでは扱いません。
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

// DA01（roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4）: circumcentric の対角 Hodge star と、
// 双対面積が符号を持つことによるメッシュ条件の診断です。
// - m_Star.m_Star1・m_Star2・m_NonPositiveStar1Count・m_FirstNonPositiveStar1 は BuildDiagonalHodgeStar と同じ計算で、
//   同じ値（ビット一致）です。違うのは m_Star.m_Star0 だけです。
// - ⋆0（頂点）: 各三角形 (v, p, q) で頂点 v が受け取る符号付き Voronoi 面積 (|vp|²·cot∠q + |vq|²·cot∠p) / 8 の和。
//   これは三角形を外心で 3 つに分けた領域の符号付き面積で、三角形ごとの 3 頂点の和はその面積に等しくなります
//   （よって ⋆0 の総和は総面積）。外心が三角形の外にある（鈍角）面では、鈍角に隣接しない側の頂点が負の寄与を受け得ます。
//   ⋆0 の符号を変えたり絶対値を取ったりはしません（Hirani ら「Delaunay Hodge Star」は絶対値では正しい解にならないとしています）。
// - 孤立頂点の ⋆0 は 0 で、m_NonPositiveStar0Count に含まれます。
// - 失敗は BuildDiagonalHodgeStar と同じ条件・同じ値です。
// SolveDecDirichletPoisson には m_Star を渡せます（⋆0 は右辺 ⋆0·f にだけ使われます）。
struct DecCircumcentricHodgeStar2D
{
    DecHodgeStar2D m_Star;
    // ⋆0 が 0 以下の頂点の数（孤立頂点を含む）と、その最小の頂点番号（なければ無効値）。
    std::uint32_t m_NonPositiveStar0Count = 0;
    VertexIndex m_FirstNonPositiveStar0;
    // 外心が三角形の外にある面（cot が負の角、つまり鈍角を持つ面）の数と、その最小の面番号（なければ無効値）。
    // 直角三角形は外心が斜辺上にあるので含みません。
    std::uint32_t m_ObtuseFaceCount = 0;
    FaceIndex m_FirstObtuseFace;
};

[[nodiscard]] GeometryResult<DecCircumcentricHodgeStar2D> BuildCircumcentricHodgeStar(const DecComplex2D& complex,
                                                                                      std::span<const math::DVec3> positions);

// DA02（roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4）: barycentric の対角 Hodge star です。
// - ⋆1（辺）: 辺を含む各三角形について、面の重心から辺の中点までの長さを足し、辺長で割った値（双対辺は重心と中点を結ぶ折れ線）。
//   非退化の三角形では常に正なので、m_NonPositiveStar1Count は 0、m_FirstNonPositiveStar1 は無効値です。
//   正三角形では重心と外心が一致し、(cot α + cot β) / 2 と同じ値になります。
// - ⋆0・⋆2: BuildDiagonalHodgeStar と同じ計算で、同じ値（ビット一致）です。
// - d0ᵀ ⋆1 d0 は一般に P1 有限要素の剛性（DifferentialTriangleMesh::GetStiffness）とは異なる行列です。
//   primal と dual の辺が直交しないためで、精度と収束は DA02 のテスト（Roadmap §15）で記録しています。
// - 失敗は BuildDiagonalHodgeStar と同じ条件・同じ値です。
[[nodiscard]] GeometryResult<DecHodgeStar2D> BuildBarycentricHodgeStar(const DecComplex2D& complex,
                                                                       std::span<const math::DVec3> positions);

// 0-form の DEC Laplacian L = d0ᵀ ⋆1 d0（頂点数 × 頂点数、対称）。L·1 = 0 で、−Δ の弱形式（質量 ⋆0 を掛けた形）です。
// 失敗: star.m_Star1 の長さが辺数と異なる場合 InvalidArgument、⋆1 に非有限値がある場合 NonFiniteInput（m_Element はどちらも NoElement）。
// 値が 0 の成分は CSR に格納しません（SparseMatrix::FromCOO の規約）。
[[nodiscard]] GeometryResult<math::SparseMatrix<double>> BuildDecLaplacian0(const DecComplex2D& complex,
                                                                           const DecHodgeStar2D& star);
}
