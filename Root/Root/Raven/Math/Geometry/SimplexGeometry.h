#pragma once
#include "Raven/Math/MathMatrix.h"
#include "Raven/Math/MathVector.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>

// Geometry / Tensor ロードマップ G05: 三角形・四面体（単体）の幾何量です。
// 既存の MathGeometry.h（float の Vec2 / Vec3 専用、double 戻り値）は変更せず、float / double 両対応のテンプレートを
// Raven::math::geometry に置きます。名前空間を分けるのは、既存の同名関数（TriangleArea、Centroid など）との
// オーバーロード解決の混乱を避けるためです。
//
// 規約:
// - 点は列ベクトル。四面体の辺行列 Dm は列が X1 - X0, X2 - X0, X3 - X0 の 3×3 行列です（Matrix は行優先格納、m[行][列]）。
// - 符号付き体積 V = det(Dm) / 6 で、Orient3D（RobustPredicate.h / MathPredicate.h）と同じ符号です。絶対体積は |V| です。
// - 長さ・面積・体積は入力座標の単位の 1・2・3 乗で、正規化はしません。
// - 「特異」の判定は相対許容値 relativeTolerance を使います（下記の各関数のコメント参照）。非有限入力は常に失敗（nullopt）です。
//   ここでの判定は浮動小数点の近似で、境界付近の厳密な判定が必要な場合は RobustPredicate.h の厳密述語を使ってください。
namespace Raven::math::geometry
{
// 特異判定の既定の相対許容値です（機械イプシロンの 16 倍）。
template<std::floating_point T>
[[nodiscard]] constexpr T DefaultRelativeTolerance() noexcept;

// 外接円・外接球です。N = 2 は外接円、N = 3 は空間内の三角形の外接円（中心は三角形の平面上）または四面体の外接球です。
template<std::floating_point T, std::size_t N>
struct Circumsphere
{
    Vector<T, N> m_Center{};
    T m_Radius = 0;
};

// 四面体の 6 辺を頂点番号の組で表します。順序は (0,1), (0,2), (0,3), (1,2), (1,3), (2,3) です。
inline constexpr std::array<std::array<std::size_t, 2>, 6> TetrahedronEdges{{{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}}};

// 2 次元三角形の符号付き面積 ((b - a) × (c - a)) / 2 です。反時計回りで正です。
template<std::floating_point T>
[[nodiscard]] T SignedTriangleArea(const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c);

// 三角形の面積ベクトル ((b - a) × (c - a)) / 2 です。向きは a → b → c を右ねじで回した法線、長さは面積です。
template<std::floating_point T>
[[nodiscard]] Vector<T, 3> TriangleAreaVector(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c);

// 3 次元三角形の（非負の）面積です。
template<std::floating_point T>
[[nodiscard]] T TriangleArea(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c);

// 2 次元三角形の（非負の）面積です。
template<std::floating_point T>
[[nodiscard]] T TriangleArea(const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c);

// 三角形の単位法線（a → b → c の右ねじ方向）です。
// |(b - a) × (c - a)| <= relativeTolerance·|b - a|·|c - a|（2 辺のなす角の正弦が許容値以下）なら退化として nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Vector<T, 3>> TriangleNormal(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance = DefaultRelativeTolerance<T>());

// 四面体の辺行列 Dm = [X1 - X0, X2 - X0, X3 - X0]（列ベクトル）です。
template<std::floating_point T>
[[nodiscard]] Matrix<T, 3> TetrahedronEdgeMatrix(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3);

// 四面体の符号付き体積 det(Dm) / 6 です。Orient3D(x0, x1, x2, x3) > 0 の向きで正です。
template<std::floating_point T>
[[nodiscard]] T SignedTetrahedronVolume(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3);

// 四面体の絶対体積 |det(Dm)| / 6 です。
template<std::floating_point T>
[[nodiscard]] T TetrahedronVolume(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3);

// 三角形の重心（3 頂点の平均）です。
template<std::floating_point T, std::size_t N>
[[nodiscard]] Vector<T, N> TriangleCentroid(const Vector<T, N>& a, const Vector<T, N>& b, const Vector<T, N>& c);

// 四面体の重心（4 頂点の平均）です。
template<std::floating_point T>
[[nodiscard]] Vector<T, 3> TetrahedronCentroid(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3);

// 三角形の辺長を |b - a|, |c - b|, |a - c| の順に返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] std::array<T, 3> TriangleEdgeLengths(const Vector<T, N>& a, const Vector<T, N>& b, const Vector<T, N>& c);

// 四面体の辺長を TetrahedronEdges の順に返します。
template<std::floating_point T>
[[nodiscard]] std::array<T, 6> TetrahedronEdgeLengths(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3);

// 2 次元三角形の外接円です。|(b - a) × (c - a)| <= relativeTolerance·|b - a|·|c - a| なら共線として nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Circumsphere<T, 2>> TriangleCircumcircle(const Vector<T, 2>& a, const Vector<T, 2>& b, const Vector<T, 2>& c, T relativeTolerance = DefaultRelativeTolerance<T>());

// 3 次元三角形の外接円（中心は三角形の平面上）です。退化判定は TriangleNormal と同じです。
template<std::floating_point T>
[[nodiscard]] std::optional<Circumsphere<T, 3>> TriangleCircumcircle(const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance = DefaultRelativeTolerance<T>());

// 四面体の外接球です。|det(Dm)| <= relativeTolerance·|e1|·|e2|·|e3|（e_i は Dm の列）なら共面として nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<Circumsphere<T, 3>> TetrahedronCircumsphere(const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance = DefaultRelativeTolerance<T>());
}
#include "Raven/Math/Geometry/SimplexGeometry.inl"
