#pragma once
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"
namespace Raven::geometry
{
using SurfaceEdge = std::array<std::uint32_t, 2>;
struct ProcessingMesh
{
    std::vector<math::DVec3> m_Points;
    std::vector<TetFace> m_Faces;
    // 任意の頂点スカラーと離散ラベル。特徴線の両端は固定する。
    std::vector<double> m_Values;
    std::vector<std::uint32_t> m_Labels;
    std::vector<SurfaceEdge> m_Features;
};
enum class EdgeEdit
{
    Split,
    Collapse,
    Flip
};
enum class SmoothMode
{
    Laplacian,
    Taubin,
    Cotangent
};
struct SurfaceProgress
{
    ProcessingMesh m_Mesh;
    std::size_t m_Updates = 0;
    bool m_Reached = false;
};
[[nodiscard]] GeometryResult<ProcessingMesh> EditSurface(const ProcessingMesh& mesh, SurfaceEdge edge, EdgeEdit edit);
[[nodiscard]] GeometryResult<ProcessingMesh> SmoothSurface(const ProcessingMesh& mesh, SmoothMode mode, unsigned passes = 1);
[[nodiscard]] GeometryResult<SurfaceProgress> SimplifySurface(const ProcessingMesh& mesh, std::size_t targetFaces);
[[nodiscard]] GeometryResult<SurfaceProgress> RemeshSurface(const ProcessingMesh& mesh, double length, std::size_t budget);
struct SurfacePin
{
    std::uint32_t m_Vertex;
    math::DVec3 m_Target;
};
struct ArapResult
{
    ProcessingMesh m_Mesh;
    std::vector<double> m_Energy;
    std::size_t m_NormalReversals = 0;
};
[[nodiscard]] GeometryResult<ArapResult> DeformArap(const ProcessingMesh& mesh, std::span<const SurfacePin> pins,
                                                    unsigned iterations);
struct CageBinding
{
    // 原入力の頂点順。調和座標では内部節点の係数はゼロ。
    std::vector<double> m_Weights;
};
[[nodiscard]] GeometryResult<CageBinding> MeanValueBinding(const ProcessingMesh& cage, math::DVec3 query);
[[nodiscard]] GeometryResult<CageBinding> HarmonicBinding(const TetMesh& cage, math::DVec3 query);
[[nodiscard]] GeometryResult<math::DVec3> ApplyBinding(const CageBinding& binding, std::span<const math::DVec3> points);
}
