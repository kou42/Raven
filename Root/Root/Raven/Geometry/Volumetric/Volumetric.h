#pragma once
#include "Raven/Geometry/Tetrahedral/Tetrahedral3D.h"

namespace Raven::geometry
{
enum class SolidPrimitive
{
    Box,
    Sphere,
    Cylinder
};
// 原点中心。半径は X、円柱軸は Z。球は XYZ、円柱は XY が等しい半寸法を指定する。
struct PrimitiveDomain
{
    SolidPrimitive m_Shape = SolidPrimitive::Box;
    math::DVec3 m_HalfExtent{1, 1, 1};
};
using ScalarField = std::function<double(const math::DVec3&)>;
[[nodiscard]] GeometryResult<double> PrimitiveDistance(const PrimitiveDomain& domain, const math::DVec3& point);
[[nodiscard]] GeometryResult<double> SurfaceDistance(std::span<const math::DVec3> points, std::span<const TetFace> faces,
                                                     const math::DVec3& query);
struct FieldGrid
{
    math::DVec3 m_Origin;
    double m_Step = 0;
    unsigned m_Divisions = 0;
    // X が最速。格子点の後に各立方体の体心値を格納する。
    std::vector<double> m_Samples;
};
[[nodiscard]] GeometryResult<FieldGrid> SampleField(const ScalarField& field, math::DVec3 origin, double step, unsigned divisions);
[[nodiscard]] GeometryResult<TetMesh> StuffSurface(const FieldGrid& grid, double snapFraction = 0.05);
[[nodiscard]] GeometryResult<TetMesh> MeshPrimitive(const PrimitiveDomain& domain, unsigned divisions);

struct FrontOptions
{
    math::DVec3 m_Seed{};
    // 各葉の中心と幅から目標辺長を返す。未指定なら境界からの生成のみ。
    std::function<double(math::DVec3, double)> m_Size;
    unsigned m_MaxDepth = 3;
    std::size_t m_MaxSteiner = 128;
};
// 外向きの閉境界と全ての面を見通せる共通の内点が必要。成功時も m_Stop を確認する。
[[nodiscard]] GeometryResult<TetProgress> AdvanceFront(std::span<const math::DVec3> points, std::span<const TetFace> faces,
                                                       const FrontOptions& options = {});
struct EnvelopeResult
{
    TetMesh m_Mesh;
    Completeness m_Completeness = Completeness::Complete;
    std::size_t m_Welded = 0;
    std::size_t m_Removed = 0;
    double m_Displacement = 0;
    double m_InitialEnergy = 0;
    double m_FinalEnergy = 0;
};
// 溶接後の星形領域が対象。除去面の幾何を含む入力全体への距離保証はない。
[[nodiscard]] GeometryResult<EnvelopeResult> MeshEnvelope(std::span<const math::DVec3> points, std::span<const TetFace> faces,
                                                          math::DVec3 seed, double tolerance);

struct VolumeAsset
{
    TetMesh m_Mesh;
    double m_MetersPerUnit = 1;
    std::vector<double> m_DensityKgPerM3;
    std::vector<std::uint32_t> m_CellRegions;
    std::vector<math::DVec3> m_BindPoints;
};
struct VolumeBinding
{
    std::uint32_t m_Cell;
    std::array<double, 4> m_Weights;
};
// ソルバーに渡す静止形状は独立所有。位置は m、体積は m³、質量は kg。
struct VolumeRestData
{
    TetMesh m_Rest;
    std::vector<std::uint32_t> m_CellRegions;
    std::vector<double> m_NodeMass;
    std::vector<VolumeBinding> m_Bindings;
};
[[nodiscard]] GeometryResult<VolumeRestData> BuildVolumeRestData(const VolumeAsset& asset);
[[nodiscard]] GeometryResult<std::vector<std::uint8_t>> EncodeVolume(const VolumeAsset& asset);
[[nodiscard]] GeometryResult<VolumeAsset> DecodeVolume(std::span<const std::uint8_t> bytes);
}
