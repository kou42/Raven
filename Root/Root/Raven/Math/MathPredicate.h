#pragma once
#include "Raven/Math/MathVector.h"
#include <array>
#include <span>
namespace Raven::math
{
// 有限座標を前提とする近似述語。厳密符号・適応精度は保証しません。
// 反時計回りで正、時計回りで負となる符号付き倍面積を返します。
[[nodiscard]] inline double Orient2D(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 列ベクトル b-a,c-a,d-a の行列式（符号付き6倍体積）を返します。
[[nodiscard]] inline double Orient3D(Vec3 a, Vec3 b, Vec3 c, Vec3 d) noexcept;

// 反時計回りの三角形の外接円内で正となる行列式を返します。
[[nodiscard]] inline double InCircle(Vec2 a, Vec2 b, Vec2 c, Vec2 p) noexcept;

// Orient3D が正の四面体の外接球内で正となる行列式を返します。
[[nodiscard]] inline double InSphere(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 p) noexcept;
// 倍面積の絶対値が許容値以下か判定します。
[[nodiscard]] inline bool IsCollinear(Vec2 a, Vec2 b, Vec2 c, double tolerance = 0) noexcept;
// 6倍体積の絶対値が許容値以下か判定します。
[[nodiscard]] inline bool IsCoplanar(Vec3 a, Vec3 b, Vec3 c, Vec3 d, double tolerance = 0) noexcept;
// 単純多角形の各頂点の回転方向が一致するか判定します。全共線は false。
[[nodiscard]] inline bool IsConvex(std::span<const Vec2> points) noexcept;
}
#include "Raven/Math/MathPredicate.inl"
