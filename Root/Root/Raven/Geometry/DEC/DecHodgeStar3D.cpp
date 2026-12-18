#include "Raven/Geometry/DEC/DecHodgeStar3D.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Raven::geometry
{
namespace
{
using MathDVec3 = math::DVec3;

// セルの 6 本の辺（頂点の添字の組）と、それぞれの対辺。辺 (i, j) の対辺は残りの 2 頂点 (k, l) です。
struct LocalEdge
{
    std::uint32_t m_First = 0;
    std::uint32_t m_Second = 0;
    std::uint32_t m_OppositeFirst = 0;
    std::uint32_t m_OppositeSecond = 0;
};

constexpr LocalEdge LocalEdges[6] = {{0, 1, 2, 3}, {0, 2, 1, 3}, {0, 3, 1, 2}, {1, 2, 0, 3}, {1, 3, 0, 2}, {2, 3, 0, 1}};

// 四面体の外心（4 頂点から等距離の点）。u = b − a、v = c − a、w = d − a として
// a + (|u|²(v×w) + |v|²(w×u) + |w|²(u×v)) / (2 u·(v×w))。分母は 12·体積で、体積の検査を通ったセルでは 0 になりません。
MathDVec3 Circumcenter(const MathDVec3& a, const MathDVec3& b, const MathDVec3& c, const MathDVec3& d)
{
    const MathDVec3 u = b - a;
    const MathDVec3 v = c - a;
    const MathDVec3 w = d - a;
    const MathDVec3 numerator = MathDVec3::Cross(v, w) * u.LengthSq() + MathDVec3::Cross(w, u) * v.LengthSq() +
                                MathDVec3::Cross(u, v) * w.LengthSq();
    return a + numerator / (2.0 * MathDVec3::Dot(u, MathDVec3::Cross(v, w)));
}
}

GeometryResult<DecHodgeStar3D> BuildDiagonalHodgeStar3D(const DecComplex3D& complex, std::span<const math::DVec3> positions)
{
    const std::uint32_t vertexCount = complex.GetVertexCount();
    if (positions.size() != vertexCount)
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        const MathDVec3& point = positions[vertex];
        if (std::isfinite(point[0]) == false || std::isfinite(point[1]) == false || std::isfinite(point[2]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, vertex);
        }
    }

    const std::uint32_t cellCount = complex.GetCellCount();
    std::vector<double> volumes(cellCount);
    for (std::uint32_t cell = 0; cell < cellCount; ++cell)
    {
        const TetVertices& vertices = complex.GetCell(cell);
        const MathDVec3& a = positions[vertices[0]];
        const MathDVec3 u = positions[vertices[1]] - a;
        const MathDVec3 v = positions[vertices[2]] - a;
        const MathDVec3 w = positions[vertices[3]] - a;
        const double sixVolume = MathDVec3::Dot(u, MathDVec3::Cross(v, w));
        double longest = 0.0;
        for (const LocalEdge& edge : LocalEdges)
        {
            longest = std::max(longest, (positions[vertices[edge.m_Second]] - positions[vertices[edge.m_First]]).Length());
        }
        // 2 次元の BuildDiagonalHodgeStar（最長辺で正規化した外積 ≤ 8ε）と同じ考え方で、最長辺³ で正規化した 6·体積を判定します。
        if (sixVolume <= 8.0 * std::numeric_limits<double>::epsilon() * longest * longest * longest)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement, cell);
        }
        volumes[cell] = sixVolume / 6.0;
    }

    DecHodgeStar3D star;
    star.m_Star0.assign(vertexCount, 0.0);
    star.m_Star1.assign(complex.GetEdgeCount(), 0.0);
    star.m_Star2.assign(complex.GetFaceCount(), 0.0);
    star.m_Star3.resize(cellCount);
    std::vector<double> dualEdgeLengths(complex.GetFaceCount(), 0.0);
    for (std::uint32_t cell = 0; cell < cellCount; ++cell)
    {
        const TetVertices& vertices = complex.GetCell(cell);
        const double volume = volumes[cell];
        star.m_Star3[cell] = 1.0 / volume;
        for (const std::uint32_t vertex : vertices)
        {
            star.m_Star0[vertex] += volume / 4.0;
        }
        // ⋆1: 対辺 (k, l) を軸に、i 側と j 側の面の法線 (l−k)×(i−k)、(l−k)×(j−k) の内積は |kl|²·(i、j の軸に垂直な成分の内積)
        // = |kl|²·|…||…|·cos θ で、外積の長さ |kl|·6·体積 で割ると |kl|·cot θ になります（θ は対辺での二面角）。
        for (const LocalEdge& edge : LocalEdges)
        {
            const MathDVec3& k = positions[vertices[edge.m_OppositeFirst]];
            const MathDVec3 axis = positions[vertices[edge.m_OppositeSecond]] - k;
            const MathDVec3 first = MathDVec3::Cross(axis, positions[vertices[edge.m_First]] - k);
            const MathDVec3 second = MathDVec3::Cross(axis, positions[vertices[edge.m_Second]] - k);
            const auto index = complex.FindEdge(VertexIndex{vertices[edge.m_First]}, VertexIndex{vertices[edge.m_Second]});
            // セルの辺は必ず複体に含まれます（DecComplex3D::Build は同じセルから辺を作るため）。
            star.m_Star1[index->m_Value] += MathDVec3::Dot(first, second) / (36.0 * volume);
        }
        // ⋆2: セルの外心から各面の平面までの、セルの内側を正とする符号付き距離。
        const MathDVec3 center = Circumcenter(positions[vertices[0]], positions[vertices[1]], positions[vertices[2]], positions[vertices[3]]);
        for (std::uint32_t omitted = 0; omitted < 4; ++omitted)
        {
            std::uint32_t faceVertices[3] = {0, 0, 0};
            std::uint32_t count = 0;
            for (std::uint32_t i = 0; i < 4; ++i)
            {
                if (i != omitted)
                {
                    faceVertices[count] = vertices[i];
                    ++count;
                }
            }
            const MathDVec3& p = positions[faceVertices[0]];
            MathDVec3 normal = MathDVec3::Cross(positions[faceVertices[1]] - p, positions[faceVertices[2]] - p);
            const double normalLength = normal.Length();
            // 内側（省いた頂点の側）を正にします。
            if (MathDVec3::Dot(normal, positions[vertices[omitted]] - p) < 0.0)
            {
                normal = normal * -1.0;
            }
            const auto index = complex.FindFace(VertexIndex{faceVertices[0]}, VertexIndex{faceVertices[1]}, VertexIndex{faceVertices[2]});
            dualEdgeLengths[index->m_Value] += MathDVec3::Dot(center - p, normal) / normalLength;
        }
    }
    for (std::uint32_t face = 0; face < complex.GetFaceCount(); ++face)
    {
        const auto& vertices = complex.GetFace(FaceIndex{face}).m_Vertices;
        const MathDVec3& p = positions[vertices[0].m_Value];
        const double area = 0.5 * MathDVec3::Cross(positions[vertices[1].m_Value] - p, positions[vertices[2].m_Value] - p).Length();
        star.m_Star2[face] = dualEdgeLengths[face] / area;
        if (star.m_Star2[face] <= 0.0)
        {
            if (star.m_NonPositiveStar2Count == 0)
            {
                star.m_FirstNonPositiveStar2 = FaceIndex{face};
            }
            ++star.m_NonPositiveStar2Count;
        }
    }
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        if (star.m_Star1[edge] <= 0.0)
        {
            if (star.m_NonPositiveStar1Count == 0)
            {
                star.m_FirstNonPositiveStar1 = EdgeIndex{edge};
            }
            ++star.m_NonPositiveStar1Count;
        }
    }
    return star;
}
}
