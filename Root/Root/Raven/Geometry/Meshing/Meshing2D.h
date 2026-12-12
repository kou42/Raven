#pragma once
#include "Raven/Geometry/Delaunay/TriangleConnectivity2D.h"
#include "Raven/Math/MathVector.h"
#include <limits>
#include <span>
#include <vector>

namespace Raven::geometry
{
// 方向は巻き数の符号を決める。内部の開いた制約には winding = 0 を指定する。
struct Segment2D
{
    std::uint32_t m_From;
    std::uint32_t m_To;
    std::int64_t m_Winding = 1;
};

struct PlanarGraph2D
{
    std::vector<math::DVec2> m_Points;
    std::vector<Segment2D> m_Segments;

    // float の入力を損失なく昇格し、交点を float へ丸め戻すことによる再交差を避ける。
    [[nodiscard]] static PlanarGraph2D FromFloat(std::span<const math::Vec2> points, std::span<const Segment2D> segments = {});
};

struct Arrangement2D
{
    PlanarGraph2D m_Graph;
    std::vector<std::uint32_t> m_InputToVertex;
    Completeness m_Completeness = Completeness::Complete;
    std::size_t m_DuplicatePoints = 0;
    std::size_t m_MergedSegments = 0;
};

struct ConstrainedMesh2D
{
    Arrangement2D m_Arrangement;
    std::vector<TriangleVertices> m_Triangles;
};

enum class PolygonMethod
{
    EarClipping,
    Monotone
};
enum class DomainRule
{
    ConvexHull,
    EvenOdd,
    NonZero
};
enum class RefinementMethod
{
    Ruppert,
    Chew
};

struct RefinementOptions2D
{
    RefinementMethod m_Method = RefinementMethod::Ruppert;
    DomainRule m_Domain = DomainRule::ConvexHull;
    double m_MinAngleDegrees = 20.0;
    double m_MaxEdgeLength = std::numeric_limits<double>::infinity();
    std::size_t m_MaxSteinerPoints = 1024;
};

// 全結果は座標と添字を所有する。交点と追加点は double、向きと空円判定は厳密符号を使う。
[[nodiscard]] GeometryResult<Arrangement2D> ArrangeSegments2D(const PlanarGraph2D& input);
// 単純な開列（終点に始点を繰り返さない）。Monotone は x、同値なら y の辞書順で単調な多角形用。
[[nodiscard]] GeometryResult<std::vector<TriangleVertices>> TriangulatePolygon2D(std::span<const math::DVec2> polygon,
                                                                                 PolygonMethod method = PolygonMethod::EarClipping);
// ConvexHull は全三角形を返す。その他は閉じた有向境界を横切る巻き数で内部だけを返す。
[[nodiscard]] GeometryResult<ConstrainedMesh2D> BuildConstrainedDelaunay2D(const PlanarGraph2D& input,
                                                                           DomainRule rule = DomainRule::ConvexHull);
// 制約分割を含む追加点の予算を超えたら CapacityExceeded。未達のメッシュは返さない。
[[nodiscard]] GeometryResult<ConstrainedMesh2D> RefineDelaunay2D(const PlanarGraph2D& input,
                                                                 const RefinementOptions2D& options = {});
}
