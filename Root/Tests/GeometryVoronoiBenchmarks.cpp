// Computational Geometry ロードマップ Stage 3（CG12–CG15）の計測です。合否判定はせず、時間と統計を出力します。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Geometry/Delaunay/*.cpp、Raven/Geometry/Voronoi/*.cpp、
// Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
// 各処理を 5 回実行した中央値（ミリ秒）を表示します。乱数の seed は固定です。Delaunay の構築時間は含めません。
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Voronoi/BoundedVoronoi2D.h"
#include "Raven/Geometry/Voronoi/FortuneVoronoi2D.h"
#include "Raven/Geometry/Voronoi/VoronoiDiagram2D.h"
#include "Raven/Geometry/Voronoi/VoronoiQueries2D.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec2;

namespace
{
constexpr int RepeatCount = 5;

template<class TFunction>
double MedianMilliseconds(TFunction&& function)
{
    std::array<double, RepeatCount> samples{};
    for (double& sample : samples)
    {
        const auto begin = std::chrono::steady_clock::now();
        function();
        const auto end = std::chrono::steady_clock::now();
        sample = std::chrono::duration<double, std::milli>(end - begin).count();
    }
    std::sort(samples.begin(), samples.end());
    return samples[RepeatCount / 2];
}
}

int main()
{
    std::printf("GeometryVoronoi benchmarks (median of %d runs)\n", RepeatCount);
    std::mt19937_64 random(20261212);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    const std::vector<DVec2> region = {DVec2{-1.0, -1.0}, DVec2{1.0, -1.0}, DVec2{1.0, 1.0}, DVec2{-1.0, 1.0}};
    for (const std::size_t count : {1000u, 10000u, 100000u})
    {
        std::vector<DVec2> points;
        for (std::size_t i = 0; i < count; ++i)
        {
            points.push_back(DVec2{uniform(random), uniform(random)});
        }
        const auto built = BuildDelaunayTriangulation2D<double>(points);
        const auto& triangulation = built->m_Triangulation;
        std::size_t vertexCount = 0;
        const double dual = MedianMilliseconds([&]()
        {
            vertexCount = BuildVoronoiDiagram2D(triangulation)->m_Vertices.size();
        });
        const double bounded = MedianMilliseconds([&]()
        {
            (void)ComputeBoundedVoronoi2D(triangulation, region);
        });
        FortuneVoronoiStatistics statistics;
        const double fortune = MedianMilliseconds([&]()
        {
            statistics = ComputeFortuneVoronoi2D<double>(points)->m_Statistics;
        });
        std::vector<DVec2> queries;
        for (int i = 0; i < 10000; ++i)
        {
            queries.push_back(DVec2{uniform(random), uniform(random)});
        }
        const double nearest = MedianMilliseconds([&]()
        {
            VertexIndex hint;
            for (const DVec2& query : queries)
            {
                hint = *FindNearestSite2D(triangulation, query, hint);
            }
        });
        std::printf("uniform square, n = %zu\n", count);
        std::printf("  dual (CG12)            %9.2f ms  voronoi-vertices=%zu\n", dual, vertexCount);
        std::printf("  bounded (CG13)         %9.2f ms\n", bounded);
        std::printf("  fortune (CG14)         %9.2f ms  circle-events=%llu stale=%llu max-arcs=%llu breakpoints/site=%.1f\n", fortune,
            static_cast<unsigned long long>(statistics.m_CircleEvents), static_cast<unsigned long long>(statistics.m_StaleCircleEvents),
            static_cast<unsigned long long>(statistics.m_MaxBeachLineArcs), static_cast<double>(statistics.m_BreakpointEvaluations) / static_cast<double>(count));
        std::printf("  nearest x10000 (CG15)  %9.2f ms  (start = previous answer)\n", nearest);
        if (count <= 10000u)
        {
            const double brute = MedianMilliseconds([&]()
            {
                (void)ComputeBoundedVoronoiBruteForce2D<double>(points, region);
            });
            std::printf("  bounded brute force    %9.2f ms\n", brute);
            const double sibson = MedianMilliseconds([&]()
            {
                for (int i = 0; i < 10; ++i)
                {
                    (void)ComputeSibsonCoordinates2D(triangulation, DVec2{queries[static_cast<std::size_t>(i)][0] * 0.9, queries[static_cast<std::size_t>(i)][1] * 0.9});
                }
            });
            std::printf("  sibson x10 (CG15)      %9.2f ms  (copies the triangulation per query)\n", sibson);
        }
    }
    return 0;
}
