#pragma once
#include "Raven/Math/MathVector.h"
#include <concepts>

// Computational Geometry ロードマップ CG04 補助: Raven::math::Vector<T, N> を Math/Precision/RobustPredicate.h の
// 厳密述語（double 入力）へ渡すための変換です。述語を再実装せず、既存の厳密述語をそのまま使います。
//
// 規約:
// - float は double へ誤差なく変換できるため、float 入力でも符号は厳密です。
// - 戻り値は -1 / 0 / +1 です。符号規約は RobustPredicate.h と同じです
//   （Orient2D: a, b, c が反時計回りなら +1。Orient3D: 列ベクトル b - a, c - a, d - a の行列式の符号。
//    反時計回りに見える三角形 a, b, c の手前側（法線側）に d があれば +1）。
// - 入力は有限値が前提です（非有限値では 0 を返します）。呼び出し側は ValidateFinitePoints などで先に検証してください。
namespace Raven::geometry
{
template<std::floating_point T>
[[nodiscard]] int ExactOrient2D(const Raven::math::Vector<T, 2>& a, const Raven::math::Vector<T, 2>& b, const Raven::math::Vector<T, 2>& c);

template<std::floating_point T>
[[nodiscard]] int ExactOrient3D(const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b, const Raven::math::Vector<T, 3>& c, const Raven::math::Vector<T, 3>& d);

// 3 点が同一直線上（重複点を含む）にあれば true です（RobustPredicate.h の AreCollinearExact）。
template<std::floating_point T>
[[nodiscard]] bool AreCollinear3D(const Raven::math::Vector<T, 3>& a, const Raven::math::Vector<T, 3>& b, const Raven::math::Vector<T, 3>& c);

// Computational Geometry ロードマップ CG16: 重み付き点の power test です（RobustPredicate.h の PowerTestSign1D / 2D / 3D）。
// 重み w の点 p の power distance は |x - p|² - w です。+1 は「持ち上げた最後の点が、他の点の持ち上げで決まる直線・平面より厳密に下」
// （重み付き Delaunay で衝突する）、-1 は上、0 は同じ直線・平面上です。
// hidden site の規約（CG17 の RegularTriangulation2D で使います）: 既存の三角形分割の持ち上げ面に対して下にない（PowerTest <= 0 の）
// 点は、三角形分割の頂点にならない hidden site です。
// 1D: a, c, b は厳密に同一直線上で a ≠ c（a = c では 0 を返します）。
template<std::floating_point T>
[[nodiscard]] int ExactPowerTest1D(const Raven::math::Vector<T, 2>& a, T weightA, const Raven::math::Vector<T, 2>& c, T weightC, const Raven::math::Vector<T, 2>& b, T weightB);

// 2D: 反時計回りの三角形 a, b, c に対する d（時計回りなら符号が反転します）。
template<std::floating_point T>
[[nodiscard]] int ExactPowerTest2D(const Raven::math::Vector<T, 2>& a, T weightA, const Raven::math::Vector<T, 2>& b, T weightB, const Raven::math::Vector<T, 2>& c, T weightC, const Raven::math::Vector<T, 2>& d, T weightD);

// 3D: ExactOrient3D(a, b, c, d) が正の四面体に対する e（負なら符号が反転します）。
template<std::floating_point T>
[[nodiscard]] int ExactPowerTest3D(const Raven::math::Vector<T, 3>& a, T weightA, const Raven::math::Vector<T, 3>& b, T weightB, const Raven::math::Vector<T, 3>& c, T weightC, const Raven::math::Vector<T, 3>& d, T weightD, const Raven::math::Vector<T, 3>& e, T weightE);
}

#include "Raven/Geometry/Core/ExactPredicates.inl"
