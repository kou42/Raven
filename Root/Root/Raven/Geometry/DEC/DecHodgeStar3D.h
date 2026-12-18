#pragma once
#include "Raven/Geometry/DEC/DecComplex3D.h"
#include "Raven/Math/MathVector.h"
#include <cstdint>
#include <span>
#include <vector>

// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA07: 四面体複体（DecComplex3D）の対角 Hodge star です。
// 計画は roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA07、記録は Raven_DEC_Roadmap.md §20 です。
//
// 構成の選択（DA00 Baseline の「⋆ の構成は DA01・DA02 の結果で決める」への決定）:
// 2 次元では、⋆0 を barycentric（面積 / 3）・⋆1 を cotan（= circumcentric）にした既存の構成（DE02）で Poisson の L2 誤差比が
// 約 4 になり、⋆1 を barycentric にした DA02 では誤差が減らず（Roadmap §15）、⋆0 を circumcentric にした DA01 では半球で
// 誤差が 1.33 倍だった（§14）。そこで 3 次元でも ⋆0 は barycentric、⋆1 は P1 剛性と一致する cot 重みにします。
//
// 値（セルは DecComplex3D のセル。体積は (p1−p0)·((p2−p0)×(p3−p0)) / 6 で、正の向きのセルで正）:
// - ⋆0（頂点）: 頂点を含むセルの体積 / 4 の和（barycentric の双対体積）。どのセルにも含まれない頂点は 0 です。
// - ⋆1（辺）: 辺 (i, j) を含む各セル (i, j, k, l) について、対辺 (k, l) の長さ · cot(対辺での二面角) / 6 を足した値。
//   セルごとの値は (l−k)×(i−k) と (l−k)×(j−k) の内積 / (36 · 体積) で計算します。これにより d0ᵀ ⋆1 d0 は四面体の
//   P1 有限要素の剛性（∫∇φi·∇φj）と同じ行列になります（DA07 のテストで、勾配から組んだ剛性と照合しています）。
//   鈍角の二面角を持つセルでは ⋆1 が 0 以下になり得ます。失敗にはせず、件数と最初の辺を記録します（2 次元の DE02 と同じ扱い）。
// - ⋆2（三角形）: circumcentric の双対辺の長さ / 三角形の面積。双対辺の長さは、三角形を含む各セルについて、セルの外心から
//   三角形の平面までの符号付き距離（セルの内側を正）を足した値です。境界の三角形は 1 セル分だけです。
//   外心がセルの外にあると距離は負になり得ます。⋆2 ≤ 0 も失敗にはせず、件数と最初の三角形を記録します。
// - ⋆3（セル）: 1 / 体積。
// - 長さ・体積の単位は頂点座標の単位です（⋆0 は長さ³、⋆1 は長さ、⋆2 は長さ⁻¹、⋆3 は長さ⁻³）。
namespace Raven::geometry
{
struct DecHodgeStar3D
{
    // 長さは順に頂点数・辺数・三角形数・セル数です。
    std::vector<double> m_Star0;
    std::vector<double> m_Star1;
    std::vector<double> m_Star2;
    std::vector<double> m_Star3;
    // ⋆1・⋆2 が 0 以下の要素の数と、その最小の番号（なければ無効値）。
    std::uint32_t m_NonPositiveStar1Count = 0;
    EdgeIndex m_FirstNonPositiveStar1;
    std::uint32_t m_NonPositiveStar2Count = 0;
    FaceIndex m_FirstNonPositiveStar2;
};

// 失敗（入力は変更しません）:
// - InvalidArgument: positions の個数が頂点数と異なる（m_Element は NoElement）。
// - NonFiniteInput: 非有限の座標（m_Element は頂点番号）。
// - DegenerateElement: 体積が 0 以下、または最長辺³ に比べて丸め誤差に近いセル（6·体積 ≤ 8ε·最長辺³。m_Element はセル番号）。
//   向きが負のセル（BuildTetMesh を通さない入力）もここで失敗します。巨大な cot や外心を作らないためです。
[[nodiscard]] GeometryResult<DecHodgeStar3D> BuildDiagonalHodgeStar3D(const DecComplex3D& complex,
                                                                      std::span<const math::DVec3> positions);
}
