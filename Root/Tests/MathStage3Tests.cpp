#include "Raven/Math/MathClosestPoint.h"
#include "Raven/Math/MathIntersection.h"
#include "Raven/Math/MathCurve.h"
#include <cstdio>
using namespace Raven::math;
int main()
{
    const Vec2 a{0, 0};
    const Vec2 b{2, 0};
    const Vec2 c{0, 2};
    const Vec3 x{0, 0, 0};
    const Vec3 y{2, 0, 0};
    const Vec3 z{0, 2, 0};
    const std::array<Vec3, 2> points{x, y};
    const std::array<float, 4> knots{0, 0, 1, 1};
    const std::array<float, 2> weights{1, 1};
    const auto spline = BSpline<Vec3>(points, knots, 1, 0.5f);
    const auto nurbs = NURBS(points, weights, knots, 1, 0.5f);
    const auto split = SplitBezier(x, y, z, x, 0.5f);
    if (Orient2D(a, b, c) != 4 || InCircle(a, b, c, {1, 1}) <= 0
        || TriangleArea(a, b, c) != 2 || PointInTriangle({0.5f, 0.5f}, a, b, c) == false
        || SegmentIntersection(a, b, {1, -1}, {1, 1}) == false
        || SegmentIntersection(a, b, {3, 0}, {4, 0})
        || ClosestPointOnTriangle({0.5f, 0.5f, 1}, x, y, z) != Vec3{0.5f, 0.5f, 0}
        || spline.has_value() == false || *spline != Vec3{1, 0, 0}
        || nurbs.has_value() == false || *nurbs != Vec3{1, 0, 0}
        || split.m_Left[3] != split.m_Right[0]
        || FlattenBezier(x, y, z, x, 4).size() != 5)
    {
        std::fputs("MathStage3 tests failed\n", stderr);
        return 1;
    }
    return 0;
}
