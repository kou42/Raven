#pragma once
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include <array>
#include <concepts>
#include <optional>

// Geometry / Tensor ロードマップ G07: 線分・三角形・四面体の最近接点と交差判定です。
// 既存の MathClosestPoint.h（float の Vec3、点のみを返す）は変更しません。ここでは最近接点に加えて、
// パラメータ・重心座標・最近接の部位（頂点・辺・面）を返し、Physics 側の衝突応答（力の分配など）に使えるようにします。
// Collider 固有の応答（押し出し量、摩擦など）は Physics に残し、ここには置きません。
//
// 最近接点は浮動小数点の近似計算です（Ericson, "Real-Time Collision Detection", 2005 の 5.1 節の領域判定と同じ考え方）。
// 交差の有無を境界上も含めて厳密に判定する場合は、double 版の SegmentIntersectsTriangleExact を使ってください。
namespace Raven::math::geometry
{
// 線分 a + t (b - a)（t ∈ [0, 1]）上の最近接点です。
template<std::floating_point T, std::size_t N>
struct SegmentClosestPoint
{
    Vector<T, N> m_Point{};
    T m_Parameter = 0;
};

// 2 本の線分間の最近接点の組です。m_FirstParameter / m_SecondParameter は各線分のパラメータ（[0, 1]）です。
template<std::floating_point T, std::size_t N>
struct SegmentPairClosestPoints
{
    Vector<T, N> m_PointOnFirst{};
    Vector<T, N> m_PointOnSecond{};
    T m_FirstParameter = 0;
    T m_SecondParameter = 0;
};

// 三角形上の最近接点が属する部位です。Edge01 は頂点 0 と 1 を結ぶ辺（頂点を除く）です。
enum class TriangleFeature
{
    Vertex0,
    Vertex1,
    Vertex2,
    Edge01,
    Edge12,
    Edge20,
    Face,
};

// 三角形上の最近接点です。m_Weights は m_Point の重心座標（非負、和は 1）です。
template<std::floating_point T>
struct TriangleClosestPoint
{
    Vector<T, 3> m_Point{};
    std::array<T, 3> m_Weights{};
    TriangleFeature m_Feature = TriangleFeature::Face;
};

// 四面体（内部を含む立体）上の最近接点です。m_IsInside は問い合わせ点が四面体の内部（境界を含む）にあったかです。
template<std::floating_point T>
struct TetrahedronClosestPoint
{
    Vector<T, 3> m_Point{};
    std::array<T, 4> m_Weights{};
    bool m_IsInside = false;
};

// 線分と三角形の交点です。m_SegmentParameter は線分のパラメータ、m_Weights は交点の三角形に対する重心座標です。
template<std::floating_point T>
struct SegmentTriangleIntersection
{
    Vector<T, 3> m_Point{};
    T m_SegmentParameter = 0;
    std::array<T, 3> m_Weights{};
};

// 線分 a–b 上の p の最近接点です。退化線分（a = b）ではパラメータ 0（点 a）を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] SegmentClosestPoint<T, N> ClosestPointOnSegment(const Vector<T, N>& p, const Vector<T, N>& a, const Vector<T, N>& b);

// 線分 p0–p1 と q0–q1 の最近接点の組です。平行な場合は最近接点が一意でないため、m_FirstParameter = 0 側の組を返します。
template<std::floating_point T, std::size_t N>
[[nodiscard]] SegmentPairClosestPoints<T, N> ClosestPointsBetweenSegments(const Vector<T, N>& p0, const Vector<T, N>& p1, const Vector<T, N>& q0, const Vector<T, N>& q1);

// 三角形 a, b, c 上の p の最近接点です。退化三角形（面積 0）では 3 辺のうち最も近い辺上の点を返します。
template<std::floating_point T>
[[nodiscard]] TriangleClosestPoint<T> ClosestPointOnTriangle(const Vector<T, 3>& p, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c);

// 四面体 x0..x3 上の p の最近接点です。p が内部（境界を含む）なら p 自身です。退化四面体と非有限入力は nullopt です。
template<std::floating_point T>
[[nodiscard]] std::optional<TetrahedronClosestPoint<T>> ClosestPointOnTetrahedron(const Vector<T, 3>& p, const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance = DefaultRelativeTolerance<T>());

// 線分 p–q と三角形 a, b, c の交点を返します（Möller–Trumbore 法を線分に制限したもの）。
// 交わらない場合、線分が三角形の平面と平行（同一平面上を含む）な場合、三角形が退化している場合は nullopt です。
// 境界付近の判定は丸めを含む近似です。
template<std::floating_point T>
[[nodiscard]] std::optional<SegmentTriangleIntersection<T>> IntersectSegmentTriangle(const Vector<T, 3>& p, const Vector<T, 3>& q, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance = DefaultRelativeTolerance<T>());

// 閉線分 p–q と閉三角形 a, b, c が共有点を持つかを厳密に判定します（RobustPredicate.h の厳密述語を使用、double のみ）。
// 端点や辺・頂点で接する場合も true です。同一平面上の場合も扱います。退化三角形（共線）と非有限入力は nullopt です。
template<std::floating_point T>
    requires std::same_as<T, double>
[[nodiscard]] std::optional<bool> SegmentIntersectsTriangleExact(const Vector<T, 3>& p, const Vector<T, 3>& q, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c);
}
#include "Raven/Math/Geometry/ClosestPoint.inl"
