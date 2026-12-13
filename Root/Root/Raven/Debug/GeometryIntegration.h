#pragma once
#include "Raven/Geometry/Meshing/Meshing2D.h"
#include "Raven/Geometry/Volumetric/Volumetric.h"
#include "Raven/Geometry/Voronoi/Voronoi3D.h"
#include "Raven/Physics/Fluid/FluidParticle.h"
#include "Raven/Physics/SoftBody/SoftBodyParticle.h"
#include "Raven/UI/Document/VectorDocument.h"
#include <string>
namespace Raven::ph
{
struct SoftBodyCloth;
}
namespace Raven::geometry
{
struct DebugGeometry
{
    std::vector<math::DVec3> m_Points;
    std::vector<TetFace> m_Faces;
    std::vector<std::array<std::uint32_t, 2>> m_Links;
};
struct FractureGeometry
{
    BoundedDiagram3D m_Diagram;
    DebugGeometry m_Debug;
};
struct FleshGeometry
{
    VolumeRestData m_Rest;
    DebugGeometry m_Debug;
};
[[nodiscard]] GeometryResult<DebugGeometry> InspectCloth(const ph::SoftBodyCloth& cloth,
                                                         std::span<const ph::SoftBodyParticle> particles);
[[nodiscard]] GeometryResult<DebugGeometry> InspectFluid(std::span<const ph::FluidParticle> particles, double radius);
[[nodiscard]] GeometryResult<DebugGeometry> InspectSvg(const PathElement& path, DomainRule rule = DomainRule::EvenOdd);
[[nodiscard]] GeometryResult<FleshGeometry> PrepareFlesh(const VolumeAsset& asset);
[[nodiscard]] GeometryResult<FractureGeometry> PrepareFracture(std::span<const math::DVec3> sites,
                                                               const ConvexPolyhedron<double>& region);
[[nodiscard]] GeometryResult<std::string> GeometryDebugSvg(const DebugGeometry& data);
}
