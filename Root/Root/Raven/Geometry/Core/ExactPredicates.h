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
}

#include "Raven/Geometry/Core/ExactPredicates.inl"
