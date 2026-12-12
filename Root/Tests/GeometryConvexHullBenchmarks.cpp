// Computational Geometry ロードマップ Stage 1（CG04–CG06）の計測です。合否判定はせず、時間を出力します。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
// 各処理を 5 回実行した中央値（ミリ秒）を表示します。乱数の seed は固定です。
#include "Raven/Geometry/ConvexHull/ConvexClipping.h"
#include "Raven/Geometry/ConvexHull/ConvexHull2D.h"
#include "Raven/Geometry/ConvexHull/ConvexHull3D.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec2;
using Raven::math::DVec3;

namespace
{
constexpr int RepeatCount = 5;

template<class TFunction>
double MedianMilliseconds(TFunction&& function, std::size_t& sink)
{
    std::array<double, RepeatCount> samples{};
    for (double& sample : samples)
    {
        const auto begin = std::chrono::steady_clock::now();
        sink += function();
        const auto end = std::chrono::steady_clock::now();
        sample = std::chrono::duration<double, std::milli>(end - begin).count();
    }
    std::sort(samples.begin(), samples.end());
    return samples[RepeatCount / 2];
}
}

int main()
{
    std::printf("GeometryConvexHull benchmarks (median of %d runs)\n", RepeatCount);
    std::size_t sink = 0;
    std::mt19937_64 random(12345);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::normal_distribution<double> normal(0.0, 1.0);
    for (const std::size_t count : {1000u, 10000u, 100000u})
    {
        std::vector<DVec2> square;
        std::vector<DVec2> circle;
        std::vector<DVec3> cube;
        std::vector<DVec3> sphere;
        for (std::size_t i = 0; i < count; ++i)
        {
            square.push_back(DVec2{uniform(random), uniform(random)});
            const double angle = (uniform(random) + 1.0) * 3.141592653589793;
            circle.push_back(DVec2{std::cos(angle), std::sin(angle)});
            cube.push_back(DVec3{uniform(random), uniform(random), uniform(random)});
            const DVec3 p{normal(random), normal(random), normal(random)};
            const double length = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            sphere.push_back(DVec3{p.x / length, p.y / length, p.z / length});
        }
        std::size_t hullVertices2D = 0;
        std::size_t hullVertices3D = 0;
        const double square2D = MedianMilliseconds([&]()
        {
            hullVertices2D = ComputeConvexHull2D<double>(square)->m_Vertices.size();
            return hullVertices2D;
        }, sink);
        const double circle2D = MedianMilliseconds([&]()
        {
            return ComputeConvexHull2D<double>(circle)->m_Vertices.size();
        }, sink);
        const double cube3D = MedianMilliseconds([&]()
        {
            hullVertices3D = ComputeConvexHull3D<double>(cube)->m_Vertices.size();
            return hullVertices3D;
        }, sink);
        const double sphere3D = MedianMilliseconds([&]()
        {
            return ComputeConvexHull3D<double>(sphere)->m_Vertices.size();
        }, sink);
        std::printf("n=%zu: ConvexHull2D uniform %.3f ms (%zu vertices), circle %.3f ms; ConvexHull3D uniform %.3f ms (%zu vertices), sphere %.3f ms\n",
            count, square2D, hullVertices2D, circle2D, cube3D, hullVertices3D, sphere3D);
    }

    // 凸多面体（球面上の点の凸包）を平面で切断する時間です。
    for (const std::size_t count : {1000u, 10000u})
    {
        std::vector<DVec3> sphere;
        for (std::size_t i = 0; i < count; ++i)
        {
            const DVec3 p{normal(random), normal(random), normal(random)};
            const double length = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            sphere.push_back(DVec3{p.x / length, p.y / length, p.z / length});
        }
        const auto hull = ComputeConvexHull3D<double>(sphere);
        ConvexPolyhedron<double> polyhedron;
        polyhedron.m_Vertices = sphere;
        polyhedron.m_Faces = hull->m_Triangles;
        const double clip = MedianMilliseconds([&]()
        {
            return ClipConvexPolyhedron<double>(polyhedron, DVec3{0, 0, 0.1}, DVec3{1, 0, 0.2}, DVec3{0, 1, 0.1})->m_Polyhedron.m_Faces.GetFaceCount();
        }, sink);
        std::printf("ClipConvexPolyhedron faces=%u: %.3f ms\n", hull->m_Triangles.GetFaceCount(), clip);
    }
    std::printf("checksum %zu\n", sink);
    return 0;
}
