#pragma once
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <optional>

// Geometry / Tensor ロードマップ G08: 四面体の品質指標です。
// 向き（符号）と品質（形の良さ）を別々に返します。品質指標はすべて向きに依存しない値（反転した四面体でも、
// 鏡像の正しい向きの四面体と同じ値）で、反転の検出は m_Orientation / m_SignedVolume で行います。
// メッシュの隣接構造や境界面抽出は Geometry 側の後続実装とし、ここでは 1 個の四面体だけを扱います。
//
// 指標の定義（いずれも相似変換（回転・反射・平行移動・一様拡大縮小）で不変、正四面体で下記の値）:
// - m_MinDihedralAngle / m_MaxDihedralAngle: 6 本の辺における内側の二面角 [rad]。正四面体は arccos(1/3) ≈ 1.2310。
//   辺 (i, j) の二面角は、残りの 2 頂点 k, l へのベクトルを辺に垂直な平面へ射影した 2 ベクトルのなす角です。
// - m_RadiusRatio: 3r / R（r は内接球、R は外接球の半径）。正四面体で 1、退化（体積 0）で 0。r = 3|V| / (4 面の面積の和)。
// - m_ConditionNumber: κ = ‖A‖_F ‖A⁻¹‖_F / 3、A = Dm W⁻¹（W は辺長 1 の正四面体の辺行列）。正四面体で 1、退化で +∞。
//   Knupp の代数的品質指標（P. M. Knupp, "Algebraic Mesh Quality Metrics", SIAM J. Sci. Comput., 2001）と同じ形の定義です
//   （文献本文はこの実装時に再確認していないため、値の検証は正四面体・相似変換・頂点の番号付けに対する不変性のテストで行います）。
//   正四面体を基準にすることで、頂点の番号付けに依存しない値になります。
// - m_MinScaledJacobian: 4 頂点それぞれで |det[3 辺]| / (3 辺の長さの積) を √2 倍した値の最小値。正四面体で 1、退化で 0。
//   頂点 i に集まる 3 辺の行列式の絶対値はどの頂点でも 6|V| です。
namespace Raven::math::geometry
{
template<std::floating_point T>
struct TetrahedronQuality
{
    // 符号付き体積 det(Dm) / 6 です。
    T m_SignedVolume = 0;
    // 符号付き体積の符号です（浮動小数点の近似）。境界付近で厳密な向きが必要な場合は Orient3DExact を使ってください。
    PredicateSign m_Orientation = PredicateSign::Zero;
    T m_MinDihedralAngle = 0;
    T m_MaxDihedralAngle = 0;
    T m_RadiusRatio = 0;
    T m_ConditionNumber = 0;
    T m_MinScaledJacobian = 0;
};

// 四面体 x0..x3 の品質指標を計算します。非有限入力と、長さ 0 の辺を持つ（頂点が重複した）四面体は nullopt です。
// 体積 0（共面）の四面体は有効な入力として、m_RadiusRatio = 0、m_MinScaledJacobian = 0、m_ConditionNumber = +∞ を返します。
template<std::floating_point T>
[[nodiscard]] std::optional<TetrahedronQuality<T>> EvaluateTetrahedronQuality(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3);
}
#include "Raven/Math/Geometry/TetrahedronQuality.inl"
