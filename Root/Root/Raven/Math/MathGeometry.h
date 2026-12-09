#pragma once
#include "Raven/Math/MathPredicate.h"
#include <optional>
namespace Raven::math
{
// 有限座標を前提とします。Vec の戻り値は float 精度です。
// 2点間の距離の二乗を返します。
[[nodiscard]] inline double DistanceSquared(Vec2 a, Vec2 b) noexcept;

// 3次元の2点間の距離の二乗を返します。
[[nodiscard]] inline double DistanceSquared(Vec3 a, Vec3 b) noexcept;

// 2点間のユークリッド距離を返します。
[[nodiscard]] inline double Distance(Vec2 a, Vec2 b) noexcept;

// 2点間のユークリッド距離を返します。
[[nodiscard]] inline double Distance(Vec3 a, Vec3 b) noexcept;

// 三角形の符号付き面積を返します。
[[nodiscard]] inline double SignedArea(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 三角形の非負面積を返します。
[[nodiscard]] inline double TriangleArea(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 多角形の符号付き面積を靴紐公式で返します。
[[nodiscard]] inline double SignedArea(std::span<const Vec2> points) noexcept;

// 単純多角形の非負面積を返します。
[[nodiscard]] inline double PolygonArea(std::span<const Vec2> points) noexcept;

// 四面体の符号付き体積を返します。
[[nodiscard]] inline double SignedVolume(Vec3 a, Vec3 b, Vec3 c, Vec3 d) noexcept;

// 四面体の非負体積を返します。
[[nodiscard]] inline double TetrahedronVolume(Vec3 a, Vec3 b, Vec3 c, Vec3 d) noexcept;

// 三角形の重心を返します。
[[nodiscard]] inline Vec2 Centroid(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 三角形の外心を返します。共線の場合は nullopt です。
[[nodiscard]] inline std::optional<Vec2> Circumcenter(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 三角形の内心を返します。退化時は nullopt です。
[[nodiscard]] inline std::optional<Vec2> Incenter(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 三角形の垂心を返します。共線の場合は nullopt です。
[[nodiscard]] inline std::optional<Vec2> Orthocenter(Vec2 a, Vec2 b, Vec2 c) noexcept;

// 点の三角形重心座標を頂点順に返します。退化時は nullopt です。
[[nodiscard]] inline std::optional<std::array<double,3>> Barycentric(Vec2 p, Vec2 a, Vec2 b, Vec2 c) noexcept;

// 2ベクトルの符号付き角度をラジアンで返します。ゼロベクトルは NaN です。
[[nodiscard]] inline double SignedAngleBetween(Vec2 a, Vec2 b) noexcept;

// 2ベクトル間の非負角度をラジアンで返します。
[[nodiscard]] inline double AngleBetween(Vec2 a, Vec2 b) noexcept;

// 直交座標を半径とラジアン偏角の順に変換します。
[[nodiscard]] inline Vec2 CartesianToPolar(Vec2 p) noexcept;

// 半径とラジアン偏角を直交座標に変換します。
[[nodiscard]] inline Vec2 PolarToCartesian(Vec2 p) noexcept;

// 軸への正射影を返します。ゼロ軸は nullopt です。
[[nodiscard]] inline std::optional<Vec3> Project(Vec3 v, Vec3 axis) noexcept;

// 軸への正射影を除いた成分を返します。
[[nodiscard]] inline std::optional<Vec3> Reject(Vec3 v, Vec3 axis) noexcept;

// 単位法線に対する反射ベクトルを返します。
[[nodiscard]] inline Vec3 Reflect(Vec3 v, Vec3 normal) noexcept;

// 単位入射方向と単位法線から屈折方向を返します。全反射は nullopt です。
[[nodiscard]] inline std::optional<Vec3> Refract(Vec3 v, Vec3 normal, float eta) noexcept;
}
#include "Raven/Math/MathGeometry.inl"
