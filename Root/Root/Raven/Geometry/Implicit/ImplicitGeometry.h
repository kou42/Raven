#pragma once
#include "Raven/Geometry/Volumetric/Volumetric.h"
#include "Raven/Geometry/Processing/SurfaceProcessing.h"

namespace Raven::geometry
{
enum class Region
{
    Outside,
    Inside,
    Boundary,
    Ambiguous
};
struct RegionSample
{
    Region m_Region = Region::Ambiguous;
    double m_Winding = 0;
};
[[nodiscard]] GeometryResult<RegionSample> QueryRegion(const ProcessingMesh& surface, math::DVec3 point);

enum class DistanceMethod
{
    Marching,
    Sweeping
};
struct DistanceGrid
{
    // X が最速。格子点だけを持つ。非負の有限値は固定、正の無限大は未知。
    unsigned m_Divisions = 0;
    double m_Step = 0;
    std::vector<double> m_Distance;
};
[[nodiscard]] GeometryResult<DistanceGrid> PropagateDistance(const DistanceGrid& seeds, DistanceMethod method);
enum class SolidOperation
{
    Union,
    Intersection,
    Difference
};
[[nodiscard]] GeometryResult<ProcessingMesh> MeshBoolean(const ProcessingMesh& a, const ProcessingMesh& b, SolidOperation operation,
                                                         double tolerance = 1e-9);

struct IsoSurface
{
    ProcessingMesh m_Mesh;
    std::vector<math::DVec3> m_Normals;
    double m_MaxQefResidual = 0;
    std::size_t m_VisitedNodes = 0;
};
using NormalField = std::function<math::DVec3(math::DVec3)>;
// 負を内部とする。外周に正の余白が必要。
[[nodiscard]] GeometryResult<IsoSurface> MarchingCubes(const FieldGrid& grid);
[[nodiscard]] GeometryResult<IsoSurface> DualContouring(const FieldGrid& grid, const NormalField& gradient = {},
                                                        bool octree = false);
struct OrientedSample
{
    math::DVec3 m_Position;
    math::DVec3 m_Normal;
};
[[nodiscard]] GeometryResult<IsoSurface> ReconstructPoisson(std::span<const OrientedSample> cloud, math::DVec3 origin, double step,
                                                            unsigned divisions);
}
