// Computational Geometry ロードマップ Stage 0（CG01–CG03）の計測です。合否判定はせず、時間を出力します。
// ビルド: Raven/Geometry/Core/*.cpp と Raven/Geometry/Topology/*.cpp を一緒にコンパイルしてリンクします。
// 入力は周期格子のトーラス（三角形 2mn 枚）で、各処理を 5 回実行した中央値を表示します。
// メモリは確保量を計測せず、主要な型の sizeof と要素数から求めた配列の大きさ（目安）だけを表示します。
#include "Raven/Geometry/Core/InputNormalization.h"
#include "Raven/Geometry/Topology/HalfEdgeMesh.h"
#include "Raven/Geometry/Topology/SelfIntersectionCandidates.h"
#include "Raven/Geometry/Topology/TopologyConversion.h"
#include "Raven/Geometry/Topology/TopologyValidation.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>
using namespace Raven::geometry;
using Raven::math::DVec3;

namespace
{
constexpr int RepeatCount = 5;

struct TorusInput
{
    std::uint32_t m_VertexCount = 0;
    PolygonList m_Polygons;
    std::vector<DVec3> m_Positions;
};

TorusInput MakeTorus(std::uint32_t m, std::uint32_t n)
{
    TorusInput input;
    input.m_VertexCount = m * n;
    const auto id = [m, n](std::uint32_t i, std::uint32_t j)
    {
        return (i % m) * n + (j % n);
    };
    for (std::uint32_t i = 0; i < m; ++i)
    {
        for (std::uint32_t j = 0; j < n; ++j)
        {
            const std::array<std::uint32_t, 3> lower{id(i, j), id(i + 1, j), id(i + 1, j + 1)};
            const std::array<std::uint32_t, 3> upper{id(i, j), id(i + 1, j + 1), id(i, j + 1)};
            input.m_Polygons.AddFace(lower);
            input.m_Polygons.AddFace(upper);
            // 大半径 3、小半径 1 のトーラス上に配置します。
            const double u = 2.0 * std::numbers::pi * i / m;
            const double v = 2.0 * std::numbers::pi * j / n;
            input.m_Positions.push_back(DVec3{(3.0 + std::cos(v)) * std::cos(u), (3.0 + std::cos(v)) * std::sin(u), std::sin(v)});
        }
    }
    return input;
}

// 処理を RepeatCount 回実行し、所要時間の中央値（ミリ秒）を返します。sink は最適化で処理が消えないようにするためです。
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
    std::printf("GeometryTopology benchmarks (median of %d runs)\n", RepeatCount);
    std::printf("sizeof: VertexIndex=%zu QuadEdgeRef=%zu QuadEdgeHandle=%zu HalfEdgeMesh=%zu QuadEdgeMesh=%zu\n",
        sizeof(VertexIndex), sizeof(QuadEdgeRef), sizeof(QuadEdgeHandle), sizeof(HalfEdgeMesh), sizeof(QuadEdgeMesh));
    std::size_t sink = 0;
    const std::array<std::array<std::uint32_t, 2>, 2> sizes{{{50, 100}, {200, 250}}};
    for (const auto& size : sizes)
    {
        const TorusInput input = MakeTorus(size[0], size[1]);
        const std::uint32_t faceCount = input.m_Polygons.GetFaceCount();
        const double normalize = MedianMilliseconds([&]()
        {
            return NormalizePoints<double, 3>(input.m_Positions)->m_Points.size();
        }, sink);
        const double build = MedianMilliseconds([&]()
        {
            return static_cast<std::size_t>(HalfEdgeMesh::Build(input.m_VertexCount, input.m_Polygons)->GetHalfEdgeCount());
        }, sink);
        const auto mesh = HalfEdgeMesh::Build(input.m_VertexCount, input.m_Polygons);
        const double toQuad = MedianMilliseconds([&]()
        {
            return static_cast<std::size_t>(ConvertToQuadEdge(*mesh)->m_Mesh.GetLiveEdgeCount());
        }, sink);
        const auto quad = ConvertToQuadEdge(*mesh);
        const double toHalf = MedianMilliseconds([&]()
        {
            return static_cast<std::size_t>(ConvertToHalfEdge(quad->m_Mesh, input.m_VertexCount)->GetFaceCount());
        }, sink);
        const double analyze = MedianMilliseconds([&]()
        {
            return static_cast<std::size_t>(AnalyzeTopology(input.m_VertexCount, input.m_Polygons)->m_EdgeCount);
        }, sink);
        const double candidates = MedianMilliseconds([&]()
        {
            return FindSelfIntersectionCandidates<double, 3>(input.m_Positions, input.m_Polygons)->size();
        }, sink);
        const std::size_t halfEdgeBytes = static_cast<std::size_t>(mesh->GetHalfEdgeCount()) * (sizeof(HalfEdgeIndex) * 3 + sizeof(VertexIndex) + sizeof(FaceIndex));
        std::printf("faces=%u vertices=%u: NormalizePoints %.3f ms, HalfEdgeMesh::Build %.3f ms, ConvertToQuadEdge %.3f ms, ConvertToHalfEdge %.3f ms, AnalyzeTopology %.3f ms, FindSelfIntersectionCandidates %.3f ms, half-edge arrays ~%zu bytes\n",
            faceCount, input.m_VertexCount, normalize, build, toQuad, toHalf, analyze, candidates, halfEdgeBytes);
    }
    std::printf("checksum %zu\n", sink);
    return 0;
}
