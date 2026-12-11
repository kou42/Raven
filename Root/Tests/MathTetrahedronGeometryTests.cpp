// Geometry / Tensor ロードマップ G2（G05–G08 基本幾何）のテストです。
// ビルド: Raven/Math/Precision/RobustPredicate.cpp を一緒にコンパイルしてリンクします。
#include "Raven/Math/Geometry/SimplexGeometry.h"
#include "Raven/Math/Geometry/BarycentricCoordinates.h"
#include "Raven/Math/Geometry/ClosestPoint.h"
#include "Raven/Math/Geometry/TetrahedronQuality.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <random>
using namespace Raven::math;
using namespace Raven::math::geometry;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

bool Near(const DVec3& a, const DVec3& b, double tolerance)
{
    return Near(a.x, b.x, tolerance) && Near(a.y, b.y, tolerance) && Near(a.z, b.z, tolerance);
}

DVec3 RandomPoint(std::mt19937_64& random, double scale = 1.0)
{
    std::uniform_real_distribution<double> uniform(-scale, scale);
    return DVec3{uniform(random), uniform(random), uniform(random)};
}

// 相似変換 x' = s Q x + t です（Q は直交行列、m_IsReflection なら行列式 -1）。
struct Similarity
{
    DMat3 m_Rotation;
    double m_Scale = 1;
    DVec3 m_Translation;
    bool m_IsReflection = false;

    DVec3 Apply(const DVec3& x) const
    {
        return m_Rotation * x * m_Scale + m_Translation;
    }
};

// 乱数の軸・角度の回転（Rodrigues の公式）と、必要なら x 軸の反転を組み合わせた相似変換を作ります。
Similarity RandomSimilarity(std::mt19937_64& random, bool isReflection)
{
    std::uniform_real_distribution<double> angle(0.0, 2.0 * std::numbers::pi);
    std::uniform_real_distribution<double> scale(0.25, 4.0);
    DVec3 axis = RandomPoint(random);
    axis = axis / axis.Length();
    const double theta = angle(random);
    const double c = std::cos(theta);
    const double s = std::sin(theta);
    const double t = 1.0 - c;
    DMat3 rotation{
        t * axis.x * axis.x + c, t * axis.x * axis.y - s * axis.z, t * axis.x * axis.z + s * axis.y,
        t * axis.x * axis.y + s * axis.z, t * axis.y * axis.y + c, t * axis.y * axis.z - s * axis.x,
        t * axis.x * axis.z - s * axis.y, t * axis.y * axis.z + s * axis.x, t * axis.z * axis.z + c};
    if (isReflection == true)
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            rotation[i][0] = -rotation[i][0];
        }
    }
    return Similarity{rotation, scale(random), RandomPoint(random, 10.0), isReflection};
}

// ---------------------------------------------------------------------------------------------------------------------
// G05
// ---------------------------------------------------------------------------------------------------------------------

void TestSimplexGeometry()
{
    const DVec2 a2{0, 0};
    const DVec2 b2{1, 0};
    const DVec2 c2{0, 1};
    Check(SignedTriangleArea(a2, b2, c2) == 0.5 && SignedTriangleArea(a2, c2, b2) == -0.5, "SignedTriangleArea unit");
    Check(TriangleArea(a2, c2, b2) == 0.5, "TriangleArea 2D unit");
    const DVec3 x0{0, 0, 0};
    const DVec3 x1{1, 0, 0};
    const DVec3 x2{0, 1, 0};
    const DVec3 x3{0, 0, 1};
    Check(TriangleArea(x0, x1, x2) == 0.5 && TriangleAreaVector(x0, x1, x2) == DVec3{0, 0, 0.5}, "TriangleArea 3D unit");
    Check(TriangleNormal(x0, x1, x2) == DVec3{0, 0, 1}, "TriangleNormal right-handed");
    Check(TriangleNormal(x0, x1, DVec3{2, 0, 0}).has_value() == false, "TriangleNormal degenerate");
    Check(SignedTetrahedronVolume(x0, x1, x2, x3) == 1.0 / 6.0 && SignedTetrahedronVolume(x1, x0, x2, x3) == -1.0 / 6.0, "SignedTetrahedronVolume unit");
    Check(TetrahedronVolume(x1, x0, x2, x3) == 1.0 / 6.0, "TetrahedronVolume absolute");
    const DMat3 dm = TetrahedronEdgeMatrix(DVec3{1, 2, 3}, DVec3{2, 2, 3}, DVec3{1, 4, 3}, DVec3{1, 2, 6});
    const DMat3 skewDm = TetrahedronEdgeMatrix(DVec3{1, 2, 3}, DVec3{2, 3, 4}, DVec3{0, 4, 3}, DVec3{1, 1, 6});
    bool columnsAreEdges = true;
    const double expected[3][3] = {{1, -1, 0}, {1, 2, -1}, {1, 0, 3}};
    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 3; ++col)
        {
            columnsAreEdges = columnsAreEdges && skewDm[row][col] == expected[row][col];
        }
    }
    Check(columnsAreEdges && dm[0][0] == 1 && dm[1][1] == 2 && dm[2][2] == 3 && dm[0][1] == 0, "TetrahedronEdgeMatrix columns are edges");
    Check(Near(dm.Determinant() / 6.0, SignedTetrahedronVolume(DVec3{1, 2, 3}, DVec3{2, 2, 3}, DVec3{1, 4, 3}, DVec3{1, 2, 6}), 1e-15), "V = det(Dm) / 6");
    Check(TetrahedronCentroid(x0, x1, x2, x3) == DVec3{0.25, 0.25, 0.25} && TriangleCentroid(x0, x1, x2) == DVec3{1.0 / 3.0, 1.0 / 3.0, 0}, "Centroids");
    const auto triangleLengths = TriangleEdgeLengths(x0, x1, x2);
    Check(triangleLengths[0] == 1 && Near(triangleLengths[1], std::sqrt(2.0), 1e-15) && triangleLengths[2] == 1, "TriangleEdgeLengths order");
    const auto tetrahedronLengths = TetrahedronEdgeLengths(x0, x1, x2, x3);
    Check(tetrahedronLengths[0] == 1 && tetrahedronLengths[2] == 1 && Near(tetrahedronLengths[5], std::sqrt(2.0), 1e-15), "TetrahedronEdgeLengths order");

    const auto circle = TriangleCircumcircle(a2, b2, c2);
    Check(circle.has_value() == true && Near(circle->m_Center.x, 0.5, 1e-15) && Near(circle->m_Center.y, 0.5, 1e-15) && Near(circle->m_Radius, std::sqrt(0.5), 1e-15), "TriangleCircumcircle 2D unit");
    Check(TriangleCircumcircle(a2, b2, DVec2{2, 0}).has_value() == false, "TriangleCircumcircle 2D collinear");
    const auto sphere = TetrahedronCircumsphere(x0, x1, x2, x3);
    Check(sphere.has_value() == true && Near(sphere->m_Center, DVec3{0.5, 0.5, 0.5}, 1e-15) && Near(sphere->m_Radius, std::sqrt(0.75), 1e-15), "TetrahedronCircumsphere unit");
    Check(TetrahedronCircumsphere(x0, x1, x2, DVec3{1, 1, 0}).has_value() == false, "TetrahedronCircumsphere coplanar");
    Check(TetrahedronCircumsphere(x0, x1, x2, DVec3{0, 0, std::numeric_limits<double>::quiet_NaN()}).has_value() == false, "TetrahedronCircumsphere NaN");

    // 外接円・外接球の中心は全頂点から等距離で、3D 三角形の外心は三角形の平面上にあります。
    std::mt19937_64 random(1);
    int circumFailures = 0;
    for (int i = 0; i < 500; ++i)
    {
        const DVec3 p0 = RandomPoint(random);
        const DVec3 p1 = RandomPoint(random);
        const DVec3 p2 = RandomPoint(random);
        const DVec3 p3 = RandomPoint(random);
        const auto c3 = TriangleCircumcircle(p0, p1, p2);
        const auto s3 = TetrahedronCircumsphere(p0, p1, p2, p3);
        if (c3.has_value() == false || s3.has_value() == false)
        {
            ++circumFailures;
            continue;
        }
        const double tolerance = 1e-9;
        const DVec3 normal = *TriangleNormal(p0, p1, p2);
        if (Near((p0 - c3->m_Center).Length(), c3->m_Radius, tolerance) == false || Near((p1 - c3->m_Center).Length(), c3->m_Radius, tolerance) == false || Near((p2 - c3->m_Center).Length(), c3->m_Radius, tolerance) == false || std::abs(DVec3::Dot(c3->m_Center - p0, normal)) > tolerance * c3->m_Radius)
        {
            ++circumFailures;
        }
        for (const DVec3& point : {p0, p1, p2, p3})
        {
            if (Near((point - s3->m_Center).Length(), s3->m_Radius, tolerance) == false)
            {
                ++circumFailures;
            }
        }
    }
    Check(circumFailures == 0, "Circumcenters are equidistant");

    // 相似変換で長さは s 倍、面積は s² 倍、体積は s³ 倍（反射で符号反転）になります。
    int scalingFailures = 0;
    for (int i = 0; i < 200; ++i)
    {
        const std::array<DVec3, 4> p{RandomPoint(random), RandomPoint(random), RandomPoint(random), RandomPoint(random)};
        const Similarity transform = RandomSimilarity(random, i % 2 == 1);
        const std::array<DVec3, 4> q{transform.Apply(p[0]), transform.Apply(p[1]), transform.Apply(p[2]), transform.Apply(p[3])};
        const double s = transform.m_Scale;
        const double orientation = transform.m_IsReflection == true ? -1.0 : 1.0;
        const auto lengthsP = TetrahedronEdgeLengths(p[0], p[1], p[2], p[3]);
        const auto lengthsQ = TetrahedronEdgeLengths(q[0], q[1], q[2], q[3]);
        for (std::size_t k = 0; k < lengthsP.size(); ++k)
        {
            if (Near(lengthsQ[k], s * lengthsP[k], 1e-12) == false)
            {
                ++scalingFailures;
            }
        }
        if (Near(TriangleArea(q[0], q[1], q[2]), s * s * TriangleArea(p[0], p[1], p[2]), 1e-12) == false)
        {
            ++scalingFailures;
        }
        if (Near(SignedTetrahedronVolume(q[0], q[1], q[2], q[3]), orientation * s * s * s * SignedTetrahedronVolume(p[0], p[1], p[2], p[3]), 1e-11) == false)
        {
            ++scalingFailures;
        }
        if (Near(TetrahedronCentroid(q[0], q[1], q[2], q[3]), transform.Apply(TetrahedronCentroid(p[0], p[1], p[2], p[3])), 1e-12) == false)
        {
            ++scalingFailures;
        }
        const auto sphereP = TetrahedronCircumsphere(p[0], p[1], p[2], p[3]);
        const auto sphereQ = TetrahedronCircumsphere(q[0], q[1], q[2], q[3]);
        if (sphereP.has_value() == true && (sphereQ.has_value() == false || Near(sphereQ->m_Radius, s * sphereP->m_Radius, 1e-9) == false || Near(sphereQ->m_Center, transform.Apply(sphereP->m_Center), 1e-8) == false))
        {
            ++scalingFailures;
        }
    }
    Check(scalingFailures == 0, "Length, area and volume scale under similarity");

    // float 版も同じ規約です。
    Check(SignedTetrahedronVolume(Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}) == 1.0f / 6.0f, "SignedTetrahedronVolume float");
}

// ---------------------------------------------------------------------------------------------------------------------
// G06
// ---------------------------------------------------------------------------------------------------------------------

void TestBarycentric()
{
    std::mt19937_64 random(2);
    int failures = 0;
    for (int i = 0; i < 300; ++i)
    {
        const std::array<DVec3, 4> x{RandomPoint(random), RandomPoint(random), RandomPoint(random), RandomPoint(random)};
        const auto gradients = TetrahedronShapeFunctionGradients(x[0], x[1], x[2], x[3]);
        if (gradients.has_value() == false)
        {
            ++failures;
            continue;
        }
        // 頂点で Kronecker delta です。
        for (std::size_t k = 0; k < 4; ++k)
        {
            const auto b = TetrahedronBarycentric(x[k], x[0], x[1], x[2], x[3]);
            for (std::size_t j = 0; j < 4; ++j)
            {
                if (b.has_value() == false || Near(b->m_Weights[j], j == k ? 1.0 : 0.0, 1e-9) == false)
                {
                    ++failures;
                }
            }
        }
        // Σ b_i = 1、再構成、Σ ∇N_i = 0、アフィン場 f(x) = g·x + c の再現です。
        const DVec3 p = RandomPoint(random, 2.0);
        const auto b = TetrahedronBarycentric(p, x[0], x[1], x[2], x[3]);
        if (b.has_value() == false)
        {
            ++failures;
            continue;
        }
        const double sum = b->m_Weights[0] + b->m_Weights[1] + b->m_Weights[2] + b->m_Weights[3];
        if (Near(sum, 1.0, 1e-12) == false || Near(InterpolateBarycentric(b->m_Weights, x[0], x[1], x[2], x[3]), p, 1e-9) == false)
        {
            ++failures;
        }
        const DVec3 gradientSum = (*gradients)[0] + (*gradients)[1] + (*gradients)[2] + (*gradients)[3];
        if (gradientSum.Length() > 1e-9 * (*gradients)[1].Length())
        {
            ++failures;
        }
        const DVec3 g = RandomPoint(random);
        const double c = 0.75;
        const auto f = [&](const DVec3& point)
        {
            return DVec3::Dot(g, point) + c;
        };
        double interpolated = 0;
        DVec3 reconstructedGradient{};
        for (std::size_t k = 0; k < 4; ++k)
        {
            interpolated += b->m_Weights[k] * f(x[k]);
            reconstructedGradient += (*gradients)[k] * f(x[k]);
        }
        if (Near(interpolated, f(p), 1e-8) == false || Near(reconstructedGradient, g, 1e-8) == false)
        {
            ++failures;
        }
        // 中心差分で b_i の勾配と一致します。
        const double h = 1e-6;
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            DVec3 offset{};
            offset[axis] = h;
            const auto plus = TetrahedronBarycentric(p + offset, x[0], x[1], x[2], x[3]);
            const auto minus = TetrahedronBarycentric(p - offset, x[0], x[1], x[2], x[3]);
            for (std::size_t k = 0; k < 4; ++k)
            {
                const double difference = (plus->m_Weights[k] - minus->m_Weights[k]) / (2.0 * h);
                if (std::abs(difference - (*gradients)[k][axis]) > 1e-5 * std::max(1.0, (*gradients)[k].Length()))
                {
                    ++failures;
                }
            }
        }
        // 位置の分類は重心座標の符号と一致します。
        const bool isInside = std::all_of(b->m_Weights.begin(), b->m_Weights.end(), [](double w)
        {
            return w > 0;
        });
        if ((b->m_Location == SimplexLocation::Inside) != isInside)
        {
            ++failures;
        }
    }
    Check(failures == 0, "Tetrahedron barycentric and shape functions");

    // 三角形（2D / 3D）です。
    const DVec2 a2{0, 0};
    const DVec2 b2{2, 0};
    const DVec2 c2{0, 2};
    const auto inside2 = TriangleBarycentric(DVec2{0.5, 0.5}, a2, b2, c2);
    Check(inside2.has_value() == true && inside2->m_Weights == std::array<double, 3>{0.5, 0.25, 0.25} && inside2->m_Location == SimplexLocation::Inside, "TriangleBarycentric 2D inside");
    const auto vertex2 = TriangleBarycentric(b2, a2, b2, c2);
    Check(vertex2.has_value() == true && vertex2->m_Weights == std::array<double, 3>{0, 1, 0} && vertex2->m_Location == SimplexLocation::Boundary, "TriangleBarycentric 2D vertex");
    const auto outside2 = TriangleBarycentric(DVec2{3, 3}, a2, b2, c2);
    Check(outside2.has_value() == true && outside2->m_Location == SimplexLocation::Outside && Near(InterpolateBarycentric(outside2->m_Weights, a2, b2, c2).x, 3.0, 1e-15), "TriangleBarycentric 2D extrapolation");
    Check(TriangleBarycentric(DVec2{0.5, 0.5}, a2, b2, DVec2{4, 0}).has_value() == false, "TriangleBarycentric 2D degenerate");
    const DVec3 a3{0, 0, 0};
    const DVec3 b3{2, 0, 0};
    const DVec3 c3{0, 2, 0};
    const auto projected = TriangleBarycentric(DVec3{0.5, 0.5, 7.0}, a3, b3, c3);
    Check(projected.has_value() == true && Near(projected->m_Weights[0], 0.5, 1e-15) && Near(projected->m_Weights[1], 0.25, 1e-15) && Near(projected->m_Weights[2], 0.25, 1e-15), "TriangleBarycentric 3D projects onto plane");

    // 悪条件（辺に比べて極端に薄い）四面体と非有限入力は失敗します。
    Check(TetrahedronBarycentric(DVec3{0.1, 0.1, 0}, DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0.3, 0.3, 1e-17}).has_value() == false, "TetrahedronBarycentric ill-conditioned");
    Check(TetrahedronShapeFunctionGradients(DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{2, 0, 0}, DVec3{0, 0, 1}).has_value() == false, "Shape functions degenerate");
    Check(TetrahedronBarycentric(DVec3{std::numeric_limits<double>::infinity(), 0, 0}, DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, 1}).has_value() == false, "TetrahedronBarycentric non-finite");

    // float 版です。
    const auto floatWeights = TetrahedronBarycentric(Vec3{0.25f, 0.25f, 0.25f}, Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1});
    Check(floatWeights.has_value() == true && floatWeights->m_Location == SimplexLocation::Inside, "TetrahedronBarycentric float");
}

// ---------------------------------------------------------------------------------------------------------------------
// G07
// ---------------------------------------------------------------------------------------------------------------------

// 三角形を細かい重心座標の格子でなめた最小距離です（最近接点の検証用の総当たり）。
double BruteForceTriangleDistance(const DVec3& p, const DVec3& a, const DVec3& b, const DVec3& c)
{
    constexpr int steps = 200;
    double best = std::numeric_limits<double>::infinity();
    for (int i = 0; i <= steps; ++i)
    {
        for (int j = 0; i + j <= steps; ++j)
        {
            const double u = double(i) / steps;
            const double v = double(j) / steps;
            best = std::min(best, (a * (1.0 - u - v) + b * u + c * v - p).Length());
        }
    }
    return best;
}

void TestClosestPoint()
{
    const DVec3 a{0, 0, 0};
    const DVec3 b{2, 0, 0};
    const auto middle = ClosestPointOnSegment(DVec3{1, 1, 0}, a, b);
    Check(middle.m_Point == DVec3{1, 0, 0} && middle.m_Parameter == 0.5, "ClosestPointOnSegment interior");
    Check(ClosestPointOnSegment(DVec3{-1, 1, 0}, a, b).m_Parameter == 0 && ClosestPointOnSegment(DVec3{5, 1, 0}, a, b).m_Parameter == 1, "ClosestPointOnSegment clamped");
    Check(ClosestPointOnSegment(DVec3{5, 1, 0}, a, a).m_Point == a, "ClosestPointOnSegment degenerate");

    const auto skew = ClosestPointsBetweenSegments(DVec3{-1, 0, 0}, DVec3{1, 0, 0}, DVec3{0, -1, 1}, DVec3{0, 1, 1});
    Check(skew.m_PointOnFirst == DVec3{0, 0, 0} && skew.m_PointOnSecond == DVec3{0, 0, 1} && skew.m_FirstParameter == 0.5 && skew.m_SecondParameter == 0.5, "ClosestPointsBetweenSegments skew");
    const auto parallel = ClosestPointsBetweenSegments(DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0.5, 1, 0}, DVec3{2, 1, 0});
    Check(Near((parallel.m_PointOnSecond - parallel.m_PointOnFirst).Length(), 1.0, 1e-15), "ClosestPointsBetweenSegments parallel distance");
    const auto points = ClosestPointsBetweenSegments(DVec3{0, 0, 0}, DVec3{0, 0, 0}, DVec3{1, 1, 0}, DVec3{1, 1, 0});
    Check(points.m_PointOnFirst == DVec3{0, 0, 0} && points.m_PointOnSecond == DVec3{1, 1, 0}, "ClosestPointsBetweenSegments points");

    // 三角形の 7 領域（頂点 3、辺 3、面）です。
    const DVec3 t0{0, 0, 0};
    const DVec3 t1{1, 0, 0};
    const DVec3 t2{0, 1, 0};
    Check(ClosestPointOnTriangle(DVec3{-1, -1, 1}, t0, t1, t2).m_Feature == TriangleFeature::Vertex0, "Triangle vertex 0 region");
    Check(ClosestPointOnTriangle(DVec3{2, -0.5, 1}, t0, t1, t2).m_Feature == TriangleFeature::Vertex1, "Triangle vertex 1 region");
    Check(ClosestPointOnTriangle(DVec3{-0.5, 2, 1}, t0, t1, t2).m_Feature == TriangleFeature::Vertex2, "Triangle vertex 2 region");
    const auto edge01 = ClosestPointOnTriangle(DVec3{0.5, -1, 1}, t0, t1, t2);
    Check(edge01.m_Feature == TriangleFeature::Edge01 && edge01.m_Point == DVec3{0.5, 0, 0} && edge01.m_Weights == std::array<double, 3>{0.5, 0.5, 0}, "Triangle edge 01 region");
    Check(ClosestPointOnTriangle(DVec3{1, 1, 1}, t0, t1, t2).m_Feature == TriangleFeature::Edge12, "Triangle edge 12 region");
    Check(ClosestPointOnTriangle(DVec3{-1, 0.5, 1}, t0, t1, t2).m_Feature == TriangleFeature::Edge20, "Triangle edge 20 region");
    const auto face = ClosestPointOnTriangle(DVec3{0.25, 0.25, 3}, t0, t1, t2);
    Check(face.m_Feature == TriangleFeature::Face && face.m_Point == DVec3{0.25, 0.25, 0}, "Triangle face region");
    const auto degenerate = ClosestPointOnTriangle(DVec3{0.5, 1, 0}, t0, t1, DVec3{2, 0, 0});
    Check(degenerate.m_Point == DVec3{0.5, 0, 0} && std::isfinite(degenerate.m_Weights[0]) == true, "Triangle degenerate uses edges");
    const auto repeated = ClosestPointOnTriangle(DVec3{0.5, 1, 0}, t0, t0, t0);
    Check(repeated.m_Point == t0, "Triangle with repeated vertices");

    // 乱数の三角形で、総当たりの最小距離以下で、重心座標が点を再構成し、部位と重心座標の 0 の位置が一致することを確かめます。
    std::mt19937_64 random(3);
    int failures = 0;
    for (int i = 0; i < 200; ++i)
    {
        const DVec3 pa = RandomPoint(random);
        const DVec3 pb = RandomPoint(random);
        const DVec3 pc = RandomPoint(random);
        const DVec3 p = RandomPoint(random, 2.0);
        const auto closest = ClosestPointOnTriangle(p, pa, pb, pc);
        const double distance = (closest.m_Point - p).Length();
        if (distance > BruteForceTriangleDistance(p, pa, pb, pc) + 1e-12)
        {
            ++failures;
        }
        const double weightSum = closest.m_Weights[0] + closest.m_Weights[1] + closest.m_Weights[2];
        if (Near(weightSum, 1.0, 1e-12) == false || Near(InterpolateBarycentric(closest.m_Weights, pa, pb, pc), closest.m_Point, 1e-12) == false)
        {
            ++failures;
        }
        for (const double weight : closest.m_Weights)
        {
            if (weight < -1e-12)
            {
                ++failures;
            }
        }
    }
    Check(failures == 0, "ClosestPointOnTriangle random");

    // 四面体: 内部は点自身、外部は 4 面の最近接点の最小と一致します。
    const DVec3 x0{0, 0, 0};
    const DVec3 x1{1, 0, 0};
    const DVec3 x2{0, 1, 0};
    const DVec3 x3{0, 0, 1};
    const auto inside = ClosestPointOnTetrahedron(DVec3{0.1, 0.1, 0.1}, x0, x1, x2, x3);
    Check(inside.has_value() == true && inside->m_IsInside == true && inside->m_Point == DVec3{0.1, 0.1, 0.1}, "ClosestPointOnTetrahedron inside");
    int tetrahedronFailures = 0;
    for (int i = 0; i < 300; ++i)
    {
        const DVec3 p = RandomPoint(random, 2.0);
        const auto closest = ClosestPointOnTetrahedron(p, x0, x1, x2, x3);
        if (closest.has_value() == false)
        {
            ++tetrahedronFailures;
            continue;
        }
        if (closest->m_IsInside == true)
        {
            continue;
        }
        const double expected = std::min({(ClosestPointOnTriangle(p, x1, x2, x3).m_Point - p).Length(), (ClosestPointOnTriangle(p, x0, x2, x3).m_Point - p).Length(), (ClosestPointOnTriangle(p, x0, x1, x3).m_Point - p).Length(), (ClosestPointOnTriangle(p, x0, x1, x2).m_Point - p).Length()});
        if (Near((closest->m_Point - p).Length(), expected, 1e-12) == false || Near(InterpolateBarycentric(closest->m_Weights, x0, x1, x2, x3), closest->m_Point, 1e-12) == false)
        {
            ++tetrahedronFailures;
        }
    }
    Check(tetrahedronFailures == 0, "ClosestPointOnTetrahedron random");
    Check(ClosestPointOnTetrahedron(DVec3{1, 1, 1}, x0, x1, x2, DVec3{1, 1, 0}).has_value() == false, "ClosestPointOnTetrahedron degenerate");

    // 線分と三角形の交差（近似）です。
    const auto hit = IntersectSegmentTriangle(DVec3{0.25, 0.25, -1}, DVec3{0.25, 0.25, 1}, t0, t1, t2);
    Check(hit.has_value() == true && hit->m_Point == DVec3{0.25, 0.25, 0} && hit->m_SegmentParameter == 0.5 && hit->m_Weights == std::array<double, 3>{0.5, 0.25, 0.25}, "IntersectSegmentTriangle hit");
    Check(IntersectSegmentTriangle(DVec3{0.25, 0.25, 0.5}, DVec3{0.25, 0.25, 1}, t0, t1, t2).has_value() == false, "IntersectSegmentTriangle segment too short");
    Check(IntersectSegmentTriangle(DVec3{1, 1, -1}, DVec3{1, 1, 1}, t0, t1, t2).has_value() == false, "IntersectSegmentTriangle miss");
    Check(IntersectSegmentTriangle(DVec3{-1, 0.2, 0}, DVec3{1, 0.2, 0}, t0, t1, t2).has_value() == false, "IntersectSegmentTriangle coplanar is parallel");
}

// 整数座標の厳密な参照です（座標は小さい整数なので int64 で誤差なく計算できます）。
struct IntVec
{
    std::int64_t x;
    std::int64_t y;
    std::int64_t z;
};

IntVec Sub(const IntVec& a, const IntVec& b)
{
    return IntVec{a.x - b.x, a.y - b.y, a.z - b.z};
}

IntVec CrossInt(const IntVec& a, const IntVec& b)
{
    return IntVec{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

std::int64_t DotInt(const IntVec& a, const IntVec& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

int SignInt(std::int64_t value)
{
    return (value > 0) - (value < 0);
}

// 平面法線 n に対する、平面内の向き sign(n · ((s - r) × (p - r))) です。
int PlaneOrient(const IntVec& n, const IntVec& r, const IntVec& s, const IntVec& p)
{
    return SignInt(DotInt(n, CrossInt(Sub(s, r), Sub(p, r))));
}

bool OnSegmentInt(const IntVec& p, const IntVec& a, const IntVec& b)
{
    return std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= p.y && p.y <= std::max(a.y, b.y) && std::min(a.z, b.z) <= p.z && p.z <= std::max(a.z, b.z);
}

// 同一平面上の閉線分の交差です（平面法線 n を使い、射影せずに 3 次元のまま判定します）。
bool CoplanarSegmentsIntersect(const IntVec& n, const IntVec& p, const IntVec& q, const IntVec& r, const IntVec& s)
{
    const int d1 = PlaneOrient(n, r, s, p);
    const int d2 = PlaneOrient(n, r, s, q);
    const int d3 = PlaneOrient(n, p, q, r);
    const int d4 = PlaneOrient(n, p, q, s);
    if (d1 * d2 < 0 && d3 * d4 < 0)
    {
        return true;
    }
    return (d1 == 0 && OnSegmentInt(p, r, s)) || (d2 == 0 && OnSegmentInt(q, r, s)) || (d3 == 0 && OnSegmentInt(r, p, q)) || (d4 == 0 && OnSegmentInt(s, p, q));
}

// 線分 p–q と三角形 a, b, c の交差を、平面との交点を有理数（分子ベクトル / 分母）で求めて判定する参照です。
bool ReferenceSegmentTriangle(const IntVec& p, const IntVec& q, const IntVec& a, const IntVec& b, const IntVec& c)
{
    const IntVec n = CrossInt(Sub(b, a), Sub(c, a));
    const std::int64_t dp = DotInt(n, Sub(p, a));
    const std::int64_t dq = DotInt(n, Sub(q, a));
    if (dp == 0 && dq == 0)
    {
        const auto inside = [&](const IntVec& x)
        {
            return PlaneOrient(n, a, b, x) >= 0 && PlaneOrient(n, b, c, x) >= 0 && PlaneOrient(n, c, a, x) >= 0;
        };
        return inside(p) || inside(q) || CoplanarSegmentsIntersect(n, p, q, a, b) || CoplanarSegmentsIntersect(n, p, q, b, c) || CoplanarSegmentsIntersect(n, p, q, c, a);
    }
    if (SignInt(dp) * SignInt(dq) > 0)
    {
        return false;
    }
    // 交点 X = p + t (q - p)、t = dp / (dp - dq)。D = dp - dq を掛けた X·D を整数で表し、三角形の各辺に対する向きを調べます。
    const std::int64_t d = dp - dq;
    const IntVec xd{p.x * d + (q.x - p.x) * dp, p.y * d + (q.y - p.y) * dp, p.z * d + (q.z - p.z) * dp};
    const auto scaled = [&](const IntVec& v)
    {
        return IntVec{v.x * d, v.y * d, v.z * d};
    };
    const int s1 = PlaneOrient(n, scaled(a), scaled(b), xd);
    const int s2 = PlaneOrient(n, scaled(b), scaled(c), xd);
    const int s3 = PlaneOrient(n, scaled(c), scaled(a), xd);
    return s1 >= 0 && s2 >= 0 && s3 >= 0;
}

void TestExactSegmentTriangle()
{
    std::mt19937_64 random(4);
    std::uniform_int_distribution<int> coordinate(-3, 3);
    std::uniform_int_distribution<int> flat(0, 4);
    int mismatch = 0;
    int degenerateCount = 0;
    int trueCount = 0;
    int coplanarCount = 0;
    for (int i = 0; i < 20000; ++i)
    {
        std::array<IntVec, 5> v{};
        // 一部のケースでは全点の z を 0 にして、同一平面上の配置を多く作ります。
        const bool isFlat = flat(random) == 0;
        for (IntVec& point : v)
        {
            point = IntVec{coordinate(random), coordinate(random), isFlat == true ? 0 : coordinate(random)};
        }
        const auto toVector = [](const IntVec& point)
        {
            return DVec3{double(point.x), double(point.y), double(point.z)};
        };
        const auto exact = SegmentIntersectsTriangleExact(toVector(v[0]), toVector(v[1]), toVector(v[2]), toVector(v[3]), toVector(v[4]));
        const IntVec normal = CrossInt(Sub(v[3], v[2]), Sub(v[4], v[2]));
        if (normal.x == 0 && normal.y == 0 && normal.z == 0)
        {
            ++degenerateCount;
            if (exact.has_value() == true)
            {
                ++mismatch;
            }
            continue;
        }
        coplanarCount += isFlat == true ? 1 : 0;
        const bool expected = ReferenceSegmentTriangle(v[0], v[1], v[2], v[3], v[4]);
        trueCount += expected == true ? 1 : 0;
        if (exact.has_value() == false || *exact != expected)
        {
            ++mismatch;
        }
    }
    Check(mismatch == 0, "SegmentIntersectsTriangleExact matches integer reference");
    Check(degenerateCount > 0 && trueCount > 0 && coplanarCount > 0, "Exact segment-triangle covers degenerate, hit and coplanar cases");
    std::printf("Segment-triangle exact: 20000 cases, %d hits, %d coplanar, %d degenerate triangles\n", trueCount, coplanarCount, degenerateCount);
    Check(SegmentIntersectsTriangleExact(DVec3{0, 0, std::numeric_limits<double>::quiet_NaN()}, DVec3{0, 0, 1}, DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}).has_value() == false, "SegmentIntersectsTriangleExact NaN");
}

// ---------------------------------------------------------------------------------------------------------------------
// G08
// ---------------------------------------------------------------------------------------------------------------------

bool SameQuality(const TetrahedronQuality<double>& a, const TetrahedronQuality<double>& b, double tolerance)
{
    return Near(a.m_MinDihedralAngle, b.m_MinDihedralAngle, tolerance) && Near(a.m_MaxDihedralAngle, b.m_MaxDihedralAngle, tolerance) && Near(a.m_RadiusRatio, b.m_RadiusRatio, tolerance) && Near(a.m_ConditionNumber, b.m_ConditionNumber, tolerance) && Near(a.m_MinScaledJacobian, b.m_MinScaledJacobian, tolerance);
}

void TestTetrahedronQuality()
{
    // 辺長 1 の正四面体です。
    const std::array<DVec3, 4> regular{DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0.5, std::sqrt(3.0) / 2.0, 0}, DVec3{0.5, std::sqrt(3.0) / 6.0, std::sqrt(2.0 / 3.0)}};
    const auto quality = EvaluateTetrahedronQuality(regular[0], regular[1], regular[2], regular[3]);
    const double regularDihedral = std::acos(1.0 / 3.0);
    Check(quality.has_value() == true && quality->m_Orientation == PredicateSign::Positive, "Regular tetrahedron orientation");
    Check(Near(quality->m_MinDihedralAngle, regularDihedral, 1e-14) && Near(quality->m_MaxDihedralAngle, regularDihedral, 1e-14), "Regular tetrahedron dihedral angles");
    Check(Near(quality->m_RadiusRatio, 1.0, 1e-14) && Near(quality->m_ConditionNumber, 1.0, 1e-14) && Near(quality->m_MinScaledJacobian, 1.0, 1e-14), "Regular tetrahedron metrics are 1");

    // 相似変換・反射・頂点の番号付けで品質値は変わらず、反射では向きだけが反転します。
    std::mt19937_64 random(5);
    int invariantFailures = 0;
    for (int i = 0; i < 100; ++i)
    {
        const std::array<DVec3, 4> p{RandomPoint(random), RandomPoint(random), RandomPoint(random), RandomPoint(random)};
        const auto base = EvaluateTetrahedronQuality(p[0], p[1], p[2], p[3]);
        const Similarity transform = RandomSimilarity(random, i % 2 == 1);
        const auto moved = EvaluateTetrahedronQuality(transform.Apply(p[0]), transform.Apply(p[1]), transform.Apply(p[2]), transform.Apply(p[3]));
        if (base.has_value() == false || moved.has_value() == false || SameQuality(*base, *moved, 1e-9) == false)
        {
            ++invariantFailures;
            continue;
        }
        const bool isFlipped = transform.m_IsReflection == true;
        if ((moved->m_Orientation == base->m_Orientation) == isFlipped)
        {
            ++invariantFailures;
        }
        std::array<int, 4> order{0, 1, 2, 3};
        do
        {
            const auto permuted = EvaluateTetrahedronQuality(p[order[0]], p[order[1]], p[order[2]], p[order[3]]);
            if (permuted.has_value() == false || SameQuality(*base, *permuted, 1e-9) == false)
            {
                ++invariantFailures;
            }
        } while (std::next_permutation(order.begin(), order.end()));
    }
    Check(invariantFailures == 0, "Quality is invariant under similarity and vertex order");

    // 直角の角を持つ単位四面体の既知値: 二面角は arccos(1/√3)〜π/2、3r/R = √3 - 1、scaled Jacobian = 1/√2。
    const auto corner = EvaluateTetrahedronQuality(DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, 1});
    Check(corner.has_value() == true && Near(corner->m_MinDihedralAngle, std::acos(1.0 / std::sqrt(3.0)), 1e-14) && Near(corner->m_MaxDihedralAngle, std::numbers::pi / 2.0, 1e-14), "Corner tetrahedron dihedral angles");
    Check(Near(corner->m_RadiusRatio, std::sqrt(3.0) - 1.0, 1e-14) && Near(corner->m_MinScaledJacobian, 1.0 / std::sqrt(2.0), 1e-14) && corner->m_ConditionNumber > 1.0, "Corner tetrahedron metrics");

    // sliver（4 点がほぼ同一平面の正方形）は二面角が 0 と π に近く、他の指標も悪化します。
    const double h = 1e-3;
    const auto sliver = EvaluateTetrahedronQuality(DVec3{1, 0, h}, DVec3{-1, 0, h}, DVec3{0, 1, -h}, DVec3{0, -1, -h});
    Check(sliver.has_value() == true && sliver->m_MinDihedralAngle < 0.01 && sliver->m_MaxDihedralAngle > std::numbers::pi - 0.01, "Sliver dihedral angles");
    Check(sliver->m_RadiusRatio < 0.01 && sliver->m_MinScaledJacobian < 0.01 && sliver->m_ConditionNumber > 100.0, "Sliver metrics");

    // 反転（頂点 2 個の入れ替え）は向きだけが変わります。
    const auto inverted = EvaluateTetrahedronQuality(regular[1], regular[0], regular[2], regular[3]);
    Check(inverted.has_value() == true && inverted->m_Orientation == PredicateSign::Negative && inverted->m_SignedVolume < 0 && SameQuality(*quality, *inverted, 1e-14), "Inverted tetrahedron");

    // 体積 0、重複頂点、非有限値です。
    const auto flatTetrahedron = EvaluateTetrahedronQuality(DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{1, 1, 0});
    Check(flatTetrahedron.has_value() == true && flatTetrahedron->m_Orientation == PredicateSign::Zero && flatTetrahedron->m_RadiusRatio == 0 && flatTetrahedron->m_MinScaledJacobian == 0 && std::isinf(flatTetrahedron->m_ConditionNumber) == true, "Zero-volume tetrahedron");
    Check(EvaluateTetrahedronQuality(DVec3{0, 0, 0}, DVec3{0, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, 1}).has_value() == false, "Duplicate vertex is invalid");
    Check(EvaluateTetrahedronQuality(DVec3{0, 0, 0}, DVec3{1, 0, 0}, DVec3{0, 1, 0}, DVec3{0, 0, std::numeric_limits<double>::quiet_NaN()}).has_value() == false, "Non-finite tetrahedron is invalid");

    // float 版です。
    const auto floatQuality = EvaluateTetrahedronQuality(Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0.5f, std::sqrt(3.0f) / 2.0f, 0}, Vec3{0.5f, std::sqrt(3.0f) / 6.0f, std::sqrt(2.0f / 3.0f)});
    Check(floatQuality.has_value() == true && std::abs(floatQuality->m_RadiusRatio - 1.0f) < 1e-5f && std::abs(floatQuality->m_ConditionNumber - 1.0f) < 1e-5f, "Quality float");
}
}

int main()
{
    TestSimplexGeometry();
    TestBarycentric();
    TestClosestPoint();
    TestExactSegmentTriangle();
    TestTetrahedronQuality();
    if (g_FailureCount != 0)
    {
        std::printf("%d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("MathTetrahedronGeometry tests passed\n");
    return 0;
}
