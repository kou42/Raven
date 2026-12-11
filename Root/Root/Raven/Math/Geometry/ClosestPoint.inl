#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
namespace Raven::math::geometry
{
namespace detail
{
template<std::floating_point T>
T Clamp01(T value)
{
    return std::clamp(value, T(0), T(1));
}

// 退化三角形の最近接点です。3 辺それぞれの最近接点のうち最も近いものを選び、部位と重心座標を対応付けます。
template<std::floating_point T>
TriangleClosestPoint<T> ClosestPointOnDegenerateTriangle(const Vector<T, 3>& p, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c)
{
    const SegmentClosestPoint<T, 3> onAB = ClosestPointOnSegment(p, a, b);
    const SegmentClosestPoint<T, 3> onBC = ClosestPointOnSegment(p, b, c);
    const SegmentClosestPoint<T, 3> onCA = ClosestPointOnSegment(p, c, a);
    const T distanceAB = (onAB.m_Point - p).LengthSq();
    const T distanceBC = (onBC.m_Point - p).LengthSq();
    const T distanceCA = (onCA.m_Point - p).LengthSq();
    // 辺上のパラメータ t から部位を決めます（端点なら頂点、それ以外は辺）。
    const auto feature = [](T t, TriangleFeature start, TriangleFeature end, TriangleFeature edge)
    {
        return t <= 0 ? start : (t >= 1 ? end : edge);
    };
    if (distanceAB <= distanceBC && distanceAB <= distanceCA)
    {
        const T t = onAB.m_Parameter;
        return TriangleClosestPoint<T>{onAB.m_Point, {T(1) - t, t, T(0)}, feature(t, TriangleFeature::Vertex0, TriangleFeature::Vertex1, TriangleFeature::Edge01)};
    }
    if (distanceBC <= distanceCA)
    {
        const T t = onBC.m_Parameter;
        return TriangleClosestPoint<T>{onBC.m_Point, {T(0), T(1) - t, t}, feature(t, TriangleFeature::Vertex1, TriangleFeature::Vertex2, TriangleFeature::Edge12)};
    }
    const T t = onCA.m_Parameter;
    return TriangleClosestPoint<T>{onCA.m_Point, {t, T(0), T(1) - t}, feature(t, TriangleFeature::Vertex2, TriangleFeature::Vertex0, TriangleFeature::Edge20)};
}

// 同一直線上にある 2 次元の点 p が、線分 a–b の範囲（両端を含む）にあるかを座標の比較で判定します（丸めなし）。
inline bool IsWithinCollinearSegment(const DenseVector<double, 2>& p, const DenseVector<double, 2>& a, const DenseVector<double, 2>& b)
{
    return std::min(a[0], b[0]) <= p[0] && p[0] <= std::max(a[0], b[0]) && std::min(a[1], b[1]) <= p[1] && p[1] <= std::max(a[1], b[1]);
}

// 2 次元の閉線分 p–q と r–s が共有点を持つかを厳密に判定します。入力は有限であることが前提です。
inline bool SegmentsIntersectExact2D(const DenseVector<double, 2>& p, const DenseVector<double, 2>& q, const DenseVector<double, 2>& r, const DenseVector<double, 2>& s)
{
    const int d1 = Orient2DSign(r, s, p);
    const int d2 = Orient2DSign(r, s, q);
    const int d3 = Orient2DSign(p, q, r);
    const int d4 = Orient2DSign(p, q, s);
    if (d1 * d2 < 0 && d3 * d4 < 0)
    {
        return true;
    }
    // 端点が相手の線分の直線上にある場合は、その線分の範囲内かで判定します。
    if (d1 == 0 && IsWithinCollinearSegment(p, r, s) == true)
    {
        return true;
    }
    if (d2 == 0 && IsWithinCollinearSegment(q, r, s) == true)
    {
        return true;
    }
    if (d3 == 0 && IsWithinCollinearSegment(r, p, q) == true)
    {
        return true;
    }
    if (d4 == 0 && IsWithinCollinearSegment(s, p, q) == true)
    {
        return true;
    }
    return false;
}
}

template<std::floating_point T, std::size_t N>
SegmentClosestPoint<T, N> ClosestPointOnSegment(const Vector<T, N>& p, const Vector<T, N>& a, const Vector<T, N>& b)
{
    const Vector<T, N> direction = b - a;
    const T lengthSq = direction.LengthSq();
    if (lengthSq == 0)
    {
        return SegmentClosestPoint<T, N>{a, T(0)};
    }
    const T t = detail::Clamp01(Vector<T, N>::Dot(p - a, direction) / lengthSq);
    return SegmentClosestPoint<T, N>{a + direction * t, t};
}

template<std::floating_point T, std::size_t N>
SegmentPairClosestPoints<T, N> ClosestPointsBetweenSegments(const Vector<T, N>& p0, const Vector<T, N>& p1, const Vector<T, N>& q0, const Vector<T, N>& q1)
{
    // Ericson, "Real-Time Collision Detection" 5.1.9 の手順です。s は第 1 線分、t は第 2 線分のパラメータです。
    const Vector<T, N> d1 = p1 - p0;
    const Vector<T, N> d2 = q1 - q0;
    const Vector<T, N> r = p0 - q0;
    const T a = d1.LengthSq();
    const T e = d2.LengthSq();
    const T f = Vector<T, N>::Dot(d2, r);
    T s = 0;
    T t = 0;
    if (a == 0 && e == 0)
    {
        // 両方とも点です。
    }
    else if (a == 0)
    {
        t = detail::Clamp01(f / e);
    }
    else
    {
        const T c = Vector<T, N>::Dot(d1, r);
        if (e == 0)
        {
            s = detail::Clamp01(-c / a);
        }
        else
        {
            const T b = Vector<T, N>::Dot(d1, d2);
            const T denominator = a * e - b * b;
            // 平行（denominator = 0）なら最近接点は一意でないため、s = 0 を選びます。
            if (denominator != 0)
            {
                s = detail::Clamp01((b * f - c * e) / denominator);
            }
            t = (b * s + f) / e;
            // t が範囲外なら t を端へ寄せ、その t に対する最良の s を求め直します。
            if (t < 0)
            {
                t = 0;
                s = detail::Clamp01(-c / a);
            }
            else if (t > 1)
            {
                t = 1;
                s = detail::Clamp01((b - c) / a);
            }
        }
    }
    return SegmentPairClosestPoints<T, N>{p0 + d1 * s, q0 + d2 * t, s, t};
}

template<std::floating_point T>
TriangleClosestPoint<T> ClosestPointOnTriangle(const Vector<T, 3>& p, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c)
{
    const Vector<T, 3> ab = b - a;
    const Vector<T, 3> ac = c - a;
    // 面積 0 の三角形では下の領域判定の分母が 0 になるため、辺ごとの最近接点に切り替えます。
    if (Vector<T, 3>::Cross(ab, ac).LengthSq() == 0)
    {
        return detail::ClosestPointOnDegenerateTriangle(p, a, b, c);
    }
    // Ericson, "Real-Time Collision Detection" 5.1.5 の領域判定です（頂点 → 辺 → 面の順に Voronoi 領域を調べます）。
    const Vector<T, 3> ap = p - a;
    const T d1 = Vector<T, 3>::Dot(ab, ap);
    const T d2 = Vector<T, 3>::Dot(ac, ap);
    if (d1 <= 0 && d2 <= 0)
    {
        return TriangleClosestPoint<T>{a, {T(1), T(0), T(0)}, TriangleFeature::Vertex0};
    }
    const Vector<T, 3> bp = p - b;
    const T d3 = Vector<T, 3>::Dot(ab, bp);
    const T d4 = Vector<T, 3>::Dot(ac, bp);
    if (d3 >= 0 && d4 <= d3)
    {
        return TriangleClosestPoint<T>{b, {T(0), T(1), T(0)}, TriangleFeature::Vertex1};
    }
    const T vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0)
    {
        const T v = d1 / (d1 - d3);
        return TriangleClosestPoint<T>{a + ab * v, {T(1) - v, v, T(0)}, TriangleFeature::Edge01};
    }
    const Vector<T, 3> cp = p - c;
    const T d5 = Vector<T, 3>::Dot(ab, cp);
    const T d6 = Vector<T, 3>::Dot(ac, cp);
    if (d6 >= 0 && d5 <= d6)
    {
        return TriangleClosestPoint<T>{c, {T(0), T(0), T(1)}, TriangleFeature::Vertex2};
    }
    const T vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0)
    {
        const T w = d2 / (d2 - d6);
        return TriangleClosestPoint<T>{a + ac * w, {T(1) - w, T(0), w}, TriangleFeature::Edge20};
    }
    const T va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
    {
        const T w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return TriangleClosestPoint<T>{b + (c - b) * w, {T(0), T(1) - w, w}, TriangleFeature::Edge12};
    }
    // 面の内部です。va + vb + vc は数学的には |ab × ac|² > 0 ですが、ほぼ退化した三角形では丸めで 0 以下になり得るため確認します。
    const T sum = va + vb + vc;
    if (sum <= 0 || std::isfinite(sum) == false)
    {
        return detail::ClosestPointOnDegenerateTriangle(p, a, b, c);
    }
    const T v = vb / sum;
    const T w = vc / sum;
    return TriangleClosestPoint<T>{a + ab * v + ac * w, {T(1) - v - w, v, w}, TriangleFeature::Face};
}

template<std::floating_point T>
std::optional<TetrahedronClosestPoint<T>> ClosestPointOnTetrahedron(const Vector<T, 3>& p, const Vector<T, 3>& x0, const Vector<T, 3>& x1, const Vector<T, 3>& x2, const Vector<T, 3>& x3, T relativeTolerance)
{
    const std::optional<BarycentricCoordinates<T, 4>> barycentric = TetrahedronBarycentric(p, x0, x1, x2, x3, relativeTolerance);
    if (barycentric.has_value() == false || detail::IsFinite(p) == false)
    {
        return std::nullopt;
    }
    if (barycentric->m_Location != SimplexLocation::Outside)
    {
        return TetrahedronClosestPoint<T>{p, barycentric->m_Weights, true};
    }
    // 重心座標 b_i < 0 は、頂点 i の対面の平面に対して p が頂点 i と反対側（外側）にあることを表します。
    // 最近接点は外側にある面のいずれかの上にあるため、それらの面だけを調べます（Ericson 5.1.6 と同じ考え方）。
    const std::array<Vector<T, 3>, 4> points{x0, x1, x2, x3};
    // 頂点 i の対面を構成する 3 頂点です。
    constexpr std::array<std::array<std::size_t, 3>, 4> faces{{{1, 2, 3}, {0, 2, 3}, {0, 1, 3}, {0, 1, 2}}};
    TetrahedronClosestPoint<T> best{};
    T bestDistance = std::numeric_limits<T>::infinity();
    for (std::size_t i = 0; i < faces.size(); ++i)
    {
        if (barycentric->m_Weights[i] >= 0)
        {
            continue;
        }
        const std::array<std::size_t, 3>& face = faces[i];
        const TriangleClosestPoint<T> candidate = ClosestPointOnTriangle(p, points[face[0]], points[face[1]], points[face[2]]);
        const T distance = (candidate.m_Point - p).LengthSq();
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best.m_Point = candidate.m_Point;
            best.m_Weights = std::array<T, 4>{};
            for (std::size_t k = 0; k < 3; ++k)
            {
                best.m_Weights[face[k]] = candidate.m_Weights[k];
            }
            best.m_IsInside = false;
        }
    }
    return best;
}

template<std::floating_point T>
std::optional<SegmentTriangleIntersection<T>> IntersectSegmentTriangle(const Vector<T, 3>& p, const Vector<T, 3>& q, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c, T relativeTolerance)
{
    if (TriangleNormal(a, b, c, relativeTolerance).has_value() == false)
    {
        return std::nullopt;
    }
    // Möller–Trumbore 法です。p + t (q - p) = a + u (b - a) + v (c - a) を Cramer の公式で解きます。
    const Vector<T, 3> edge1 = b - a;
    const Vector<T, 3> edge2 = c - a;
    const Vector<T, 3> direction = q - p;
    const Vector<T, 3> h = Vector<T, 3>::Cross(direction, edge2);
    const T determinant = Vector<T, 3>::Dot(edge1, h);
    // determinant は線分方向と三角形の法線の内積に比例します。長さで正規化した値が小さい場合は平行（同一平面を含む）とみなします。
    if (std::isfinite(determinant) == false || std::abs(determinant) <= relativeTolerance * edge1.Length() * edge2.Length() * direction.Length())
    {
        return std::nullopt;
    }
    const T inverse = T(1) / determinant;
    const Vector<T, 3> s = p - a;
    const T u = Vector<T, 3>::Dot(s, h) * inverse;
    if (u < 0 || u > 1)
    {
        return std::nullopt;
    }
    const Vector<T, 3> sCrossEdge1 = Vector<T, 3>::Cross(s, edge1);
    const T v = Vector<T, 3>::Dot(direction, sCrossEdge1) * inverse;
    if (v < 0 || u + v > 1)
    {
        return std::nullopt;
    }
    const T t = Vector<T, 3>::Dot(edge2, sCrossEdge1) * inverse;
    if (t < 0 || t > 1)
    {
        return std::nullopt;
    }
    return SegmentTriangleIntersection<T>{p + direction * t, t, {T(1) - u - v, u, v}};
}

template<std::floating_point T>
    requires std::same_as<T, double>
std::optional<bool> SegmentIntersectsTriangleExact(const Vector<T, 3>& p, const Vector<T, 3>& q, const Vector<T, 3>& a, const Vector<T, 3>& b, const Vector<T, 3>& c)
{
    const DenseVector<double, 3> dp = ToDense(p);
    const DenseVector<double, 3> dq = ToDense(q);
    const DenseVector<double, 3> da = ToDense(a);
    const DenseVector<double, 3> db = ToDense(b);
    const DenseVector<double, 3> dc = ToDense(c);
    const std::optional<bool> isCollinear = AreCollinearExact(da, db, dc);
    if (isCollinear.has_value() == false || *isCollinear == true)
    {
        return std::nullopt;
    }
    const std::optional<PredicateSign> sideP = Orient3DExact(da, db, dc, dp);
    const std::optional<PredicateSign> sideQ = Orient3DExact(da, db, dc, dq);
    if (sideP.has_value() == false || sideQ.has_value() == false)
    {
        return std::nullopt;
    }
    if (*sideP == PredicateSign::Zero && *sideQ == PredicateSign::Zero)
    {
        // 同一平面上です。三角形の射影が退化しない座標平面（法線の非ゼロ成分に対応する軸を落とす）へ射影して 2 次元で判定します。
        // 平面から座標平面への射影は、射影した三角形が退化しない限り平面上で単射なので、共有点の有無は保たれます。
        for (std::size_t dropped = 0; dropped < 3; ++dropped)
        {
            const std::size_t i = (dropped + 1) % 3;
            const std::size_t j = (dropped + 2) % 3;
            const DenseVector<double, 2> pa{da[i], da[j]};
            const DenseVector<double, 2> pb{db[i], db[j]};
            const DenseVector<double, 2> pc{dc[i], dc[j]};
            if (Orient2DSign(pa, pb, pc) == 0)
            {
                continue;
            }
            const DenseVector<double, 2> pp{dp[i], dp[j]};
            const DenseVector<double, 2> pq{dq[i], dq[j]};
            if (ClassifyPointInTriangle(pp, pa, pb, pc) != SimplexLocation::Outside || ClassifyPointInTriangle(pq, pa, pb, pc) != SimplexLocation::Outside)
            {
                return true;
            }
            return detail::SegmentsIntersectExact2D(pp, pq, pa, pb) || detail::SegmentsIntersectExact2D(pp, pq, pb, pc) || detail::SegmentsIntersectExact2D(pp, pq, pc, pa);
        }
        // 非共線の三角形では、いずれかの射影が必ず退化しないため、ここには到達しません。
        return std::nullopt;
    }
    if (*sideP == *sideQ)
    {
        // 両端点が平面の同じ側にあります。
        return false;
    }
    // 線分は平面と 1 点で交わる（または端点で接する）ため、直線 pq が閉三角形を通るかを、
    // 直線と各辺がなす四面体の向きで判定します。向きに厳密に逆符号の組がなければ通ります。
    const int edgeAB = static_cast<int>(*Orient3DExact(dp, dq, da, db));
    const int edgeBC = static_cast<int>(*Orient3DExact(dp, dq, db, dc));
    const int edgeCA = static_cast<int>(*Orient3DExact(dp, dq, dc, da));
    const bool hasPositive = edgeAB > 0 || edgeBC > 0 || edgeCA > 0;
    const bool hasNegative = edgeAB < 0 || edgeBC < 0 || edgeCA < 0;
    return (hasPositive && hasNegative) == false;
}
}
