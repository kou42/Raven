// Computational Geometry ロードマップ Stage 2（CG07–CG11）の計測です。合否判定はせず、時間と統計を出力します。
// ビルド: Raven/Geometry/Core/*.cpp、Raven/Geometry/Topology/*.cpp、Raven/Geometry/Delaunay/*.cpp、
// Raven/Math/Precision/RobustPredicate.cpp を一緒にリンクします。
// 各処理を 5 回実行した中央値（ミリ秒）を表示します。乱数の seed は固定です。
// 統計（歩行距離・キャビティの大きさ・述語の fallback 率）は最後の 1 回の値です。
// メモリは構造の要素数（三角形スロット数・Quad-Edge のレコード数）を表示します（ピークメモリの計測はしていません）。
#include "Raven/Geometry/Delaunay/DelaunayDivideConquer2D.h"
#include "Raven/Geometry/Delaunay/DelaunayTriangulation2D.h"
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

double Ratio(std::uint64_t numerator, std::uint64_t denominator)
{
    return denominator == 0 ? 0.0 : static_cast<double>(numerator) / static_cast<double>(denominator);
}

void PrintIncremental(const char* name, std::size_t count, const std::vector<DVec2>& points, const DelaunayBuildOptions& options)
{
    DelaunayStatistics statistics;
    std::uint32_t slots = 0;
    const double milliseconds = MedianMilliseconds([&]()
    {
        const auto built = BuildDelaunayTriangulation2D<double>(points, options);
        statistics = built->m_Triangulation.GetStatistics();
        slots = built->m_Triangulation.GetConnectivity().GetSlotCount();
    });
    std::printf("  %-26s n=%-7zu %9.2f ms  walk/insert=%6.2f  cavity/insert=%5.2f  flips/insert=%5.2f  incircle-fallback=%.4f  orient-fallback=%.4f  linear-scan=%llu  slots=%u\n",
        name, count, milliseconds,
        Ratio(statistics.m_WalkSteps, statistics.m_Insertions),
        Ratio(statistics.m_CavityTriangles, statistics.m_Insertions),
        Ratio(statistics.m_Flips, statistics.m_Insertions),
        Ratio(statistics.m_InCircleFallbacks, statistics.m_InCircleTests),
        Ratio(statistics.m_Orient2DFallbacks, statistics.m_Orient2DTests),
        static_cast<unsigned long long>(statistics.m_LinearScanFallbacks),
        slots);
}
}

int main()
{
    std::printf("GeometryDelaunay benchmarks (median of %d runs)\n", RepeatCount);
    std::mt19937_64 random(20261212);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    for (const std::size_t count : {1000u, 10000u, 100000u})
    {
        std::vector<DVec2> square;
        for (std::size_t i = 0; i < count; ++i)
        {
            square.push_back(DVec2{uniform(random), uniform(random)});
        }
        // 格子（共円が最も多い入力）は点数が近い正方形にします。
        std::vector<DVec2> grid;
        std::size_t side = 1;
        while (side * side < count)
        {
            ++side;
        }
        for (std::size_t i = 0; i < side * side; ++i)
        {
            grid.push_back(DVec2{static_cast<double>(i % side), static_cast<double>(i / side)});
        }
        std::printf("uniform square, n = %zu\n", count);
        PrintIncremental("BowyerWatson / Input", count, square, DelaunayBuildOptions{DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionOrder::Input, 1});
        PrintIncremental("BowyerWatson / Random", count, square, DelaunayBuildOptions{DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionOrder::Random, 1});
        PrintIncremental("BowyerWatson / BRIO", count, square, DelaunayBuildOptions{DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionOrder::SpatialBrio, 1});
        PrintIncremental("Lawson / BRIO", count, square, DelaunayBuildOptions{DelaunayInsertionMethod::LawsonFlip, DelaunayInsertionOrder::SpatialBrio, 1});
        DelaunayDivideConquerStatistics divideStatistics;
        std::uint32_t records = 0;
        const double divide = MedianMilliseconds([&]()
        {
            const auto result = ComputeDelaunayDivideConquer2D<double>(square);
            divideStatistics = result->m_Statistics;
            records = result->m_Mesh.GetRecordCount();
        });
        std::printf("  %-26s n=%-7zu %9.2f ms  incircle-fallback=%.4f  orient-fallback=%.4f  deleted-edges=%llu  quad-edge-records=%u\n",
            "DivideConquer", count, divide,
            Ratio(divideStatistics.m_InCircleFallbacks, divideStatistics.m_InCircleTests),
            Ratio(divideStatistics.m_Orient2DFallbacks, divideStatistics.m_Orient2DTests),
            static_cast<unsigned long long>(divideStatistics.m_DeletedEdges), records);

        // 動的更新: BRIO で構築した後、10% の頂点を削除・10% を移動します（構築時間は含めません）。
        auto built = BuildDelaunayTriangulation2D<double>(square);
        auto& triangulation = built->m_Triangulation;
        const std::size_t updates = count / 10u;
        const auto removeBegin = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < updates; ++i)
        {
            (void)triangulation.RemoveVertex(VertexIndex{static_cast<std::uint32_t>(i * 7u % count)});
        }
        const auto removeEnd = std::chrono::steady_clock::now();
        triangulation.ResetStatistics();
        const auto moveBegin = std::chrono::steady_clock::now();
        std::size_t moved = 0;
        for (std::uint32_t v = 0; v < count && moved < updates; ++v)
        {
            if (triangulation.IsVertexAlive(VertexIndex{v}) == true)
            {
                (void)triangulation.MoveVertex(VertexIndex{v}, DVec2{uniform(random), uniform(random)});
                ++moved;
            }
        }
        const auto moveEnd = std::chrono::steady_clock::now();
        std::printf("  %-26s n=%-7zu remove %zu: %8.2f ms  move %zu: %8.2f ms  rebuild-fallbacks=%llu\n",
            "Dynamic (BW/BRIO)", count, updates, std::chrono::duration<double, std::milli>(removeEnd - removeBegin).count(), moved,
            std::chrono::duration<double, std::milli>(moveEnd - moveBegin).count(), static_cast<unsigned long long>(triangulation.GetStatistics().m_RebuildFallbacks));

        std::printf("integer grid, n = %zu\n", grid.size());
        PrintIncremental("BowyerWatson / BRIO", grid.size(), grid, DelaunayBuildOptions{DelaunayInsertionMethod::BowyerWatson, DelaunayInsertionOrder::SpatialBrio, 1});
        PrintIncremental("Lawson / BRIO", grid.size(), grid, DelaunayBuildOptions{DelaunayInsertionMethod::LawsonFlip, DelaunayInsertionOrder::SpatialBrio, 1});
        const double divideGrid = MedianMilliseconds([&]()
        {
            const auto result = ComputeDelaunayDivideConquer2D<double>(grid);
            divideStatistics = result->m_Statistics;
        });
        std::printf("  %-26s n=%-7zu %9.2f ms  incircle-fallback=%.4f\n", "DivideConquer", grid.size(), divideGrid, Ratio(divideStatistics.m_InCircleFallbacks, divideStatistics.m_InCircleTests));
    }
    std::printf("sizeof: TriangleConnectivity2D=%zu DelaunayTriangulation2D<double>=%zu QuadEdgeMesh=%zu\n", sizeof(TriangleConnectivity2D), sizeof(DelaunayTriangulation2D<double>), sizeof(QuadEdgeMesh));
    return 0;
}
