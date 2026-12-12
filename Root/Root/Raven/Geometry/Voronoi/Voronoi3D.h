#pragma once
#include "Raven/Geometry/ConvexHull/ConvexClipping.h"
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"

namespace Raven::geometry
{
struct DualEdge3D
{
    std::uint32_t m_Start;
    // UINT32_MAX は凸包の外向きに延びる半直線。有限辺の方向はゼロ。
    std::uint32_t m_End;
    math::DVec3 m_Direction{};
};

struct DualFace3D
{
    std::array<std::uint32_t, 2> m_Sites;
    // 閉路または半直線を両端とする鎖。辺の向きは隣の辺と共有する端点から決まる。
    std::vector<std::uint32_t> m_Edges;
    bool m_IsUnbounded = false;
};

struct DualCell3D
{
    std::vector<std::uint32_t> m_Faces;
    bool m_IsUnbounded = false;
};

struct VoronoiDiagram3D
{
    std::vector<math::DVec3> m_Vertices;
    std::vector<std::uint32_t> m_TetToVertex;
    std::vector<DualEdge3D> m_Edges;
    std::vector<DualFace3D> m_Faces;
    std::vector<DualCell3D> m_Cells;
};

// BuildDelaunay3D の出力を対象とする。セル番号は重複統合後の点番号。
[[nodiscard]] GeometryResult<VoronoiDiagram3D> ComputeVoronoi3D(const DelaunayVolume& volume);

struct CellFaceSource3D
{
    std::uint32_t m_RegionFace = UINT32_MAX;
    std::uint32_t m_Neighbor = UINT32_MAX;
};

struct BoundedCell3D
{
    ConvexPolyhedron<double> m_Shape;
    std::vector<CellFaceSource3D> m_Sources;
    double m_Volume = 0;
    math::DVec3 m_Centroid{};
};

struct BoundedDiagram3D
{
    std::vector<BoundedCell3D> m_Cells;
    std::size_t m_ClipCount = 0;
};

enum class CellSearch3D
{
    KDTree,
    AllPairs
};

// 領域は外向きの閉凸多面体。面 ID を切断後も保持する。空セルの重心は使用しない。
[[nodiscard]] GeometryResult<BoundedCell3D> MakeRegionCell3D(const ConvexPolyhedron<double>& region);
[[nodiscard]] GeometryResult<BoundedCell3D> ClipCell3D(const BoundedCell3D& cell, const math::DVec3& a, const math::DVec3& b,
                                                       const math::DVec3& c, std::uint32_t neighbor);
[[nodiscard]] GeometryResult<BoundedDiagram3D> ComputeBoundedVoronoi3D(std::span<const math::DVec3> sites,
                                                                       const ConvexPolyhedron<double>& region,
                                                                       CellSearch3D search = CellSearch3D::KDTree);
// power = |x-site|² - weight。セル番号は入力順。範囲外による空セルと hidden は別の概念。
[[nodiscard]] GeometryResult<BoundedDiagram3D> ComputePowerDiagram3D(std::span<const math::DVec3> sites,
                                                                     std::span<const double> weights,
                                                                     const ConvexPolyhedron<double>& region,
                                                                     CellSearch3D search = CellSearch3D::KDTree);
}
