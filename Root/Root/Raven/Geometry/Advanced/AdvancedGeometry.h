#pragma once
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
#include "Raven/Geometry/Weighted/PowerDiagram2D.h"

namespace Raven::geometry
{
struct FilteredSimplex
{
    std::vector<std::uint32_t> m_Vertices;
    double m_Birth = 0;
};
struct AlphaShape
{
    std::vector<math::DVec3> m_Points;
    // 半径そのもの。各単体は最初に出現する半径を持ち、同時刻は低次元を先にする。
    std::vector<FilteredSimplex> m_Filtration;
    std::vector<VertexIndex> m_InputToVertex;
    Completeness m_Completeness = Completeness::Complete;
    std::uint32_t m_DuplicateCount = 0;
};
[[nodiscard]] GeometryResult<AlphaShape> BuildAlphaShape(std::span<const math::DVec3> points);
// 体積部分の外向き境界と、四面体に含まれない孤立三角形を返す。
[[nodiscard]] GeometryResult<std::vector<TetFace>> AlphaBoundary(const AlphaShape& shape, double radius);
struct PersistenceInterval
{
    unsigned m_Dimension;
    double m_Birth;
    double m_Death;
};
struct Homology
{
    std::vector<FilteredSimplex> m_Order;
    // F2 上の境界行列。各列は非ゼロ行の昇順リスト。
    std::vector<std::vector<std::uint32_t>> m_Boundary;
    std::array<std::size_t, 4> m_Betti{};
    std::vector<PersistenceInterval> m_Intervals;
};
[[nodiscard]] GeometryResult<Homology> ComputeHomology(std::span<const FilteredSimplex> filtration,
                                                       double radius = std::numeric_limits<double>::infinity());

enum class TransportStop
{
    Converged,
    IterationLimit,
    EmptyCell,
    Stalled
};
struct TransportResult
{
    BoundedVoronoi2D m_Diagram;
    std::vector<double> m_Weights;
    double m_MaxResidual = 0;
    std::size_t m_Iterations = 0;
    TransportStop m_Stop = TransportStop::IterationLimit;
};
// 凸領域上の単位面密度。重みの自由度は先頭サイトをゼロに固定して除く。
[[nodiscard]] GeometryResult<TransportResult> SolveTransport2D(std::span<const math::DVec2> sites,
                                                               std::span<const math::DVec2> region, std::span<const double> targets,
                                                               double tolerance = 1e-9, std::size_t limit = 64);
}
