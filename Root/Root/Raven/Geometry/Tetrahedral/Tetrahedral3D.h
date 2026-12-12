#pragma once
#include "Raven/Geometry/Core/GeometryIndex.h"
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Math/MathVector.h"
#include <array>
#include <functional>
#include <span>
#include <vector>

namespace Raven::geometry
{
using TetVertices = std::array<std::uint32_t, 4>;
using TetFace = std::array<std::uint32_t, 3>;

struct TetMesh
{
    std::vector<math::DVec3> m_Points;
    std::vector<TetVertices> m_Cells;
    // 各頂点の対面を共有するセル番号。境界では UINT32_MAX。面の向きは外向き。
    std::vector<TetVertices> m_Neighbors;
    std::vector<TetFace> m_Boundary;
    double m_Volume = 0;
};

namespace detail
{
[[nodiscard]] GeometryResult<TetMesh> TriangulateUniqueSites3D(std::span<const math::DVec3> points,
                                                               std::span<const double> weights);
}

struct DelaunayVolume
{
    TetMesh m_Mesh;
    std::vector<VertexIndex> m_InputToVertex;
    Completeness m_Completeness = Completeness::Complete;
    std::uint32_t m_DuplicateCount = 0;
};

enum class SolidLocation
{
    Outside,
    Boundary,
    Inside
};
enum class TetStop
{
    TargetReached,
    PointLimit,
    Stalled,
    IterationLimit
};

struct TetRefinement
{
    double m_MaxRadiusEdge = 2;
    double m_MinAngleRadians = 0;
    std::function<double(const math::DVec3&)> m_MaxEdgeLength;
    std::size_t m_MaxSteiner = 128;
};

struct TetProgress
{
    TetMesh m_Mesh;
    TetStop m_Stop = TetStop::Stalled;
    std::size_t m_Updates = 0;
};

// Build は正向きの入力のみ受理する。更新 API は返却されたメッシュを入力とし、元の配列は変更しない。
[[nodiscard]] GeometryResult<TetMesh> BuildTetMesh(std::span<const math::DVec3> points, std::span<const TetVertices> cells);
[[nodiscard]] GeometryResult<DelaunayVolume> BuildDelaunay3D(std::span<const math::DVec3> points);
[[nodiscard]] GeometryResult<std::uint32_t> LocateTet(const TetMesh& mesh, const math::DVec3& point);
// cavity はセル番号。2, 3, 4 セルをそれぞれ 3, 2, 4 セルへ置換する。
[[nodiscard]] GeometryResult<TetMesh> FlipTets(const TetMesh& mesh, std::span<const std::uint32_t> cavity);
// 整合した向きの閉三角形面を対象に、入れ子を偶奇で分類する。
[[nodiscard]] GeometryResult<SolidLocation> ClassifyClosedSurface(std::span<const math::DVec3> points,
                                                                  std::span<const TetFace> faces, const math::DVec3& query);
[[nodiscard]] GeometryResult<TetMesh> RecoverPlc(std::span<const math::DVec3> points, std::span<const TetFace> faces,
                                                 std::size_t maxSteiner = 128);
[[nodiscard]] GeometryResult<TetProgress> RefineTets(const TetMesh& mesh, const TetRefinement& options = {});
[[nodiscard]] GeometryResult<TetProgress> ImproveSlivers(const TetMesh& mesh, double minAngleRadians, double minScaledJacobian,
                                                         std::size_t maxUpdates = 32);
}
