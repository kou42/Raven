// Computational Geometry ロードマップ Stage 4（CG16–CG18）の計測です。合否判定はせず、時間と統計を出力します。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Geometry/Delaunay/*.cpp、Raven/Geometry/Voronoi/*.cpp、
// Raven/Geometry/Weighted/*.cpp、Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
// 各処理を 5 回実行した中央値（ミリ秒）を表示します。乱数の seed は固定です。
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
#include "Raven/Geometry/Weighted/PowerDiagram2D.h"
#include "Raven/Geometry/Weighted/RegularTriangulation2D.h"
#include "Raven/Math/Precision/RobustPredicate.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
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

double Percent(std::uint64_t part, std::uint64_t total)
{
    return total == 0 ? 0.0 : 100.0 * static_cast<double>(part) / static_cast<double>(total);
}

void PrintRegular(const char* label, double milliseconds, const RegularTriangulation2D<double>& triangulation, std::size_t count)
{
    const RegularTriangulationStatistics& statistics = triangulation.GetStatistics();
    const std::uint64_t inserted = statistics.m_Insertions - statistics.m_HiddenInsertions;
    std::printf("  %-26s %9.2f ms  vertices=%u hidden=%u triangles=%zu cavity/insert=%.2f walk/insert=%.2f power-fallback=%.2f%% orient-fallback=%.2f%%\n", label, milliseconds,
        triangulation.GetVertexCount(), triangulation.GetHiddenCount(), triangulation.GetTriangles().size(),
        inserted == 0 ? 0.0 : static_cast<double>(statistics.m_CavityTriangles) / static_cast<double>(inserted),
        static_cast<double>(statistics.m_WalkSteps) / static_cast<double>(count),
        Percent(statistics.m_PowerTestFallbacks, statistics.m_PowerTests), Percent(statistics.m_Orient2DFallbacks, statistics.m_Orient2DTests));
}
}

int main()
{
    std::printf("GeometryWeighted benchmarks (median of %d runs)\n", RepeatCount);
    std::mt19937_64 random(20261212);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);

    // CG16: 述語 1 回あたりの時間です（一様乱数の入力。InCircle / InSphere と比べます）。
    {
        constexpr int CallCount = 1000000;
        std::vector<Raven::math::DenseVector<double, 3>> points(static_cast<std::size_t>(CallCount) + 4u);
        std::vector<double> weights(points.size());
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            points[i] = Raven::math::DenseVector<double, 3>{uniform(random), uniform(random), uniform(random)};
            weights[i] = uniform(random) * 0.1;
        }
        const auto two = [&](std::size_t i)
        {
            return Raven::math::DenseVector<double, 2>{points[i][0], points[i][1]};
        };
        int checksum = 0;
        const double inCircle = MedianMilliseconds([&]()
        {
            for (std::size_t i = 0; i < static_cast<std::size_t>(CallCount); ++i)
            {
                checksum += Raven::math::InCircleSign(two(i), two(i + 1u), two(i + 2u), two(i + 3u));
            }
        });
        const double power2 = MedianMilliseconds([&]()
        {
            for (std::size_t i = 0; i < static_cast<std::size_t>(CallCount); ++i)
            {
                checksum += Raven::math::PowerTestSign2D(two(i), weights[i], two(i + 1u), weights[i + 1u], two(i + 2u), weights[i + 2u], two(i + 3u), weights[i + 3u]);
            }
        });
        const double inSphere = MedianMilliseconds([&]()
        {
            for (std::size_t i = 0; i < static_cast<std::size_t>(CallCount); ++i)
            {
                checksum += Raven::math::InSphereSign(points[i], points[i + 1u], points[i + 2u], points[i + 3u], points[i + 4u]);
            }
        });
        const double power3 = MedianMilliseconds([&]()
        {
            for (std::size_t i = 0; i < static_cast<std::size_t>(CallCount); ++i)
            {
                checksum += Raven::math::PowerTestSign3D(points[i], weights[i], points[i + 1u], weights[i + 1u], points[i + 2u], weights[i + 2u], points[i + 3u], weights[i + 3u], points[i + 4u], weights[i + 4u]);
            }
        });
        std::printf("predicates (uniform random, %d calls)\n", CallCount);
        std::printf("  InCircle      %6.1f ns/call\n", inCircle * 1.0e6 / CallCount);
        std::printf("  PowerTest2D   %6.1f ns/call\n", power2 * 1.0e6 / CallCount);
        std::printf("  InSphere      %6.1f ns/call\n", inSphere * 1.0e6 / CallCount);
        std::printf("  PowerTest3D   %6.1f ns/call  (checksum %d)\n", power3 * 1.0e6 / CallCount, checksum);
    }

    const std::vector<DVec2> region = {DVec2{-1.0, -1.0}, DVec2{1.0, -1.0}, DVec2{1.0, 1.0}, DVec2{-1.0, 1.0}};
    for (const std::size_t count : {1000u, 10000u, 100000u})
    {
        std::vector<DVec2> points;
        std::vector<double> weights;
        std::vector<double> zeros(count, 0.0);
        // 重みは [0, s²)（s = 2 / √n は点の平均間隔の目安）の一様乱数です。一部の点が hidden になります。
        const double spacing = 2.0 / std::sqrt(static_cast<double>(count));
        std::uniform_real_distribution<double> weightDistribution(0.0, spacing * spacing);
        for (std::size_t i = 0; i < count; ++i)
        {
            points.push_back(DVec2{uniform(random), uniform(random)});
            weights.push_back(weightDistribution(random));
        }
        std::printf("uniform square, n = %zu\n", count);
        RegularTriangulation2D<double> regular;
        const double build = MedianMilliseconds([&]()
        {
            regular = *BuildRegularTriangulation2D<double>(points, weights);
        });
        PrintRegular("regular / BRIO (CG17)", build, regular, count);
        RegularTriangulation2D<double> unweighted;
        const double buildZero = MedianMilliseconds([&]()
        {
            unweighted = *BuildRegularTriangulation2D<double>(points, zeros);
        });
        PrintRegular("regular, zero weights", buildZero, unweighted, count);
        const double delaunay = MedianMilliseconds([&]()
        {
            (void)BuildDelaunayTriangulation2D<double>(points);
        });
        std::printf("  %-26s %9.2f ms\n", "delaunay / BW / BRIO", delaunay);
        const double dual = MedianMilliseconds([&]()
        {
            (void)BuildPowerDiagram2D(regular);
        });
        std::printf("  %-26s %9.2f ms\n", "power dual (CG18)", dual);
        BoundedVoronoi2D bounded;
        const double boundedTime = MedianMilliseconds([&]()
        {
            bounded = *ComputeBoundedPowerDiagram2D(regular, region);
        });
        std::printf("  %-26s %9.2f ms\n", "power bounded (CG18)", boundedTime);
        const double gradient = MedianMilliseconds([&]()
        {
            (void)ComputePowerCellAreaGradient2D(bounded, points);
        });
        std::printf("  %-26s %9.2f ms\n", "area gradient (CG18)", gradient);
        if (count <= 10000u)
        {
            const double setWeight = MedianMilliseconds([&]()
            {
                RegularTriangulation2D<double> copy = regular;
                (void)copy.SetWeight(VertexIndex{0}, weights[0] * 2.0);
            });
            std::printf("  %-26s %9.2f ms  (full rebuild, includes copying)\n", "set weight", setWeight);
        }
        if (count <= 1000u)
        {
            const double brute = MedianMilliseconds([&]()
            {
                (void)ComputeBoundedPowerDiagramBruteForce2D<double>(points, weights, region);
            });
            std::printf("  %-26s %9.2f ms\n", "power bounded brute force", brute);
        }
    }

    // 退化の多い入力: 整数格子と小さな整数の重み（power test の fallback 率の確認）です。
    for (const int size : {32, 100, 317})
    {
        std::vector<DVec2> points;
        std::vector<double> weights;
        std::uniform_int_distribution<int> weightDistribution(-2, 2);
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                points.push_back(DVec2{static_cast<double>(x), static_cast<double>(y)});
                weights.push_back(static_cast<double>(weightDistribution(random)) * 0.25);
            }
        }
        RegularTriangulation2D<double> regular;
        const double build = MedianMilliseconds([&]()
        {
            regular = *BuildRegularTriangulation2D<double>(points, weights);
        });
        std::printf("integer grid %d x %d, weights in {-0.5, -0.25, 0, 0.25, 0.5}\n", size, size);
        PrintRegular("regular / BRIO (CG17)", build, regular, points.size());
    }
    return 0;
}
