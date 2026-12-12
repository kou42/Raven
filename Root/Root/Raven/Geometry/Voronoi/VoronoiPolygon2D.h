#pragma once
#include "Raven/Math/MathVector.h"
#include <cstdint>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG12–CG15 共通: Voronoi の構成座標（外心・セル多角形）を扱う補助関数です。
//
// 規約:
// - 座標はすべて double の構成値（近似）です。位相の判定には使わず、出力座標と面積・重心の計算だけに使います。
// - 多角形は反時計回りの頂点列で、最後の頂点から最初の頂点へ閉じます。
namespace Raven::geometry
{
// 三角形 (a, b, c) の外心です。a を原点に平行移動してから計算し、桁落ちを抑えます。3 点が同一直線上なら非有限値になります。
[[nodiscard]] Raven::math::DVec2 ComputeCircumcenter2D(const Raven::math::DVec2& a, const Raven::math::DVec2& b, const Raven::math::DVec2& c);

// 多角形の符号付き面積（反時計回りなら正）です。最初の頂点を原点に平行移動して計算します。3 頂点未満は 0 です。
[[nodiscard]] double ComputePolygonArea2D(std::span<const Raven::math::DVec2> polygon);

// 多角形の重心（面積重心）です。面積が 0 の場合は頂点の平均です。空なら (0, 0) です。
[[nodiscard]] Raven::math::DVec2 ComputePolygonCentroid2D(std::span<const Raven::math::DVec2> polygon);

// 凸多角形を、site から site・neighbor の垂直二等分線の site 側（|x - site|² <= |x - neighbor|²）に切り取ります
// （Sutherland–Hodgman）。半平面は 2 (neighbor - site)·(x - site) <= |neighbor - site|² で、site を原点に平行移動して評価します。
// labels は各辺（頂点 i から i + 1）の出所で、切り取りで新しくできた辺には newLabel を付けます。labels が空なら更新しません。
// 結果が 3 頂点未満になった場合は空にします。
void ClipPolygonByBisector2D(std::vector<Raven::math::DVec2>& polygon, std::vector<std::uint32_t>& labels, const Raven::math::DVec2& site, const Raven::math::DVec2& neighbor, std::uint32_t newLabel);
}
