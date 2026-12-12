#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Math/MathVector.h"
#include <concepts>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

// Computational Geometry ロードマップ CG14: Fortune の掃引線法による 2 次元 Voronoi 図です（比較用の拡張）。
// S. Fortune, "A sweepline algorithm for Voronoi diagrams", Algorithmica 2, 1987。
//
// 規約:
// - 掃引線は y の大きい方から小さい方へ動きます。beach line は放物線の弧の列（std::list）で、site event では弧を線形に探します
//   （平衡木は使いません。一様な入力では beach line の弧の数は点数の平方根程度です）。
// - circle event の発生判定（3 つの弧の breakpoint が収束するか）は厳密な Orient2D < 0 で決めます。
//   一方、イベントの順序（円の最下点 y = 中心の y - 半径）と breakpoint の位置は平方根を含む double の近似計算です。
//   既存の厳密述語ではこれらを厳密に比較できないため、同じ y の site・共円・イベントの競合では、
//   CG12（Delaunay の双対）と位相が一致しないことがあり得ます。結果の検証は CG13 のセルとの比較で行います。
// - 共円の 4 点以上では、同じ位置の Voronoi 頂点が複数でき、その間に長さ 0 に近い辺ができます（統合しません）。
// - 完全に一致する重複 site は統合します（Completeness::Partial）。site 番号は重複を除いた点の初出順です。
namespace Raven::geometry
{
struct FortuneVoronoiEdge2D
{
    static constexpr std::uint32_t NoVertex = std::numeric_limits<std::uint32_t>::max();

    // 辺の両側の site です（m_SiteA < m_SiteB）。
    std::uint32_t m_SiteA = 0;
    std::uint32_t m_SiteB = 0;
    // 端点の Voronoi 頂点です。無限に伸びる端は NoVertex です（片方だけなら半直線、両方なら直線）。
    std::uint32_t m_VertexA = NoVertex;
    std::uint32_t m_VertexB = NoVertex;
};

struct FortuneVoronoiStatistics
{
    std::uint64_t m_SiteEvents = 0;
    std::uint64_t m_CircleEvents = 0;
    // 取り消された（弧が先に消えた・隣接が変わった）ため処理しなかった circle event の数です。
    std::uint64_t m_StaleCircleEvents = 0;
    std::uint64_t m_MaxBeachLineArcs = 0;
    // site event で弧を探すときに評価した breakpoint の数です。
    std::uint64_t m_BreakpointEvaluations = 0;
};

struct FortuneVoronoiResult
{
    std::vector<Raven::math::DVec2> m_Vertices;
    std::vector<FortuneVoronoiEdge2D> m_Edges;
    std::vector<VertexIndex> m_InputToSite;
    std::vector<std::uint32_t> m_SiteToInput;
    // 重複を除いた site の座標（site 番号の順）です。
    std::vector<Raven::math::DVec2> m_Sites;
    std::uint32_t m_DuplicateCount = 0;
    Completeness m_Completeness = Completeness::Complete;
    FortuneVoronoiStatistics m_Statistics;
};

// 重複を除いた site（double）から Voronoi 図を作ります（m_Vertices / m_Edges / m_Statistics だけを設定します）。
// sites に重複がないことが前提です。
[[nodiscard]] FortuneVoronoiResult ComputeFortuneVoronoiFromUniqueSites2D(std::span<const Raven::math::DVec2> sites);

// 非有限値は NonFiniteInput（m_Element は点の添字）、点数が上限以上なら CapacityExceeded です。空の入力は空の結果です。
template<std::floating_point T>
[[nodiscard]] GeometryResult<FortuneVoronoiResult> ComputeFortuneVoronoi2D(std::span<const Raven::math::Vector<T, 2>> sites);

// 辺から site の隣接リストを作ります（長さ 0 に近い辺も含みます）。CG13 の ComputeBoundedVoronoiFromNeighbors2D に渡せます。
[[nodiscard]] std::vector<std::vector<std::uint32_t>> CollectFortuneNeighbors2D(const FortuneVoronoiResult& result);
}

#include "Raven/Geometry/Voronoi/FortuneVoronoi2D.inl"
