#include "Raven/Debug/GeometryIntegration.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Geometry/Spatial/Spatial3D.h"
#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>

namespace Raven::geometry
{
namespace
{
using Id = std::uint32_t;
using V = math::DVec3;
constexpr auto invalid = GeometryStatus::InvalidArgument;
V Promote(math::Vec3 v)
{
    return V{v[0], v[1], v[2]};
}
bool Finite(V v)
{
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
}
GeometryResult<DebugGeometry> InspectCloth(const ph::SoftBodyCloth& cloth, std::span<const ph::SoftBodyParticle> particles)
{
    if (cloth.Rows == 0 || cloth.Columns == 0 || cloth.Rows == UINT32_MAX || cloth.Columns == UINT32_MAX ||
        cloth.ParticleIndices.size() >= UINT32_MAX ||
        cloth.ParticleIndices.size() != (size_t(cloth.Rows) + 1) * (size_t(cloth.Columns) + 1))
    {
        return MakeGeometryError(invalid);
    }
    DebugGeometry out;
    // Solver の配列は再確保され得るため、ローカル番号のまま位置を複製して参照寿命を切る。
    for (auto i : cloth.ParticleIndices)
    {
        if (i >= particles.size())
        {
            return MakeGeometryError(GeometryStatus::IndexOutOfRange, i);
        }
        auto p = Promote(particles[i].Position);
        if (Finite(p) == false)
        {
            return MakeGeometryError(invalid, i);
        }
        out.m_Points.push_back(p);
    }
    // SoftBodyClothBuilder の曲げ拘束と同じ BL–TR 対角線を使う。
    for (Id y = 0; y < cloth.Rows; ++y)
    {
        for (Id x = 0; x < cloth.Columns; ++x)
        {
            Id tl = y * (cloth.Columns + 1) + x;
            Id bl = tl + cloth.Columns + 1;
            out.m_Faces.push_back({tl, bl, tl + 1});
            out.m_Faces.push_back({bl, bl + 1, tl + 1});
        }
    }
    return out;
}
GeometryResult<DebugGeometry> InspectFluid(std::span<const ph::FluidParticle> particles, double radius)
{
    if (particles.empty() || particles.size() >= UINT32_MAX || std::isfinite(radius) == false || radius <= 0)
    {
        return MakeGeometryError(invalid);
    }
    DebugGeometry out;
    for (auto& particle : particles)
    {
        out.m_Points.push_back(Promote(particle.Position));
    }
    auto tree = PointTree3D::Build(out.m_Points);
    if (tree.HasValue() == false)
    {
        return MakeGeometryError(tree.GetError());
    }
    for (Id i = 0; i < particles.size(); ++i)
    {
        auto neighbors = tree->Radius(out.m_Points[i], radius);
        if (neighbors.HasValue() == false)
        {
            return MakeGeometryError(neighbors.GetError());
        }
        for (auto hit : *neighbors)
        {
            if (hit.m_Index > i)
            {
                out.m_Links.push_back({i, hit.m_Index});
            }
        }
    }
    return out;
}
GeometryResult<DebugGeometry> InspectSvg(const PathElement& path, DomainRule rule)
{
    if (path.Subpaths.size() != path.SubpathClosed.size() || (rule != DomainRule::EvenOdd && rule != DomainRule::NonZero))
    {
        return MakeGeometryError(invalid);
    }
    PlanarGraph2D graph;
    for (size_t j = 0; j < path.Subpaths.size(); ++j)
    {
        if (path.SubpathClosed[j] == false)
        {
            continue;
        }
        const auto& line = path.Subpaths[j];
        size_t n = line.size();
        if (n > 1 && (line.front() - line.back()).Length() == 0)
        {
            --n;
        }
        if (n < 3 || n >= UINT32_MAX - graph.m_Points.size())
        {
            return MakeGeometryError(invalid, j);
        }
        Id base = static_cast<Id>(graph.m_Points.size());
        for (Id i = 0; i < n; ++i)
        {
            graph.m_Points.push_back({line[i][0], line[i][1]});
            graph.m_Segments.push_back({base + i, base + static_cast<Id>((i + 1) % n)});
        }
    }
    if (graph.m_Points.empty())
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    auto mesh = BuildConstrainedDelaunay2D(graph, rule);
    if (mesh.HasValue() == false)
    {
        return MakeGeometryError(mesh.GetError());
    }
    DebugGeometry out;
    for (auto p : mesh->m_Arrangement.m_Graph.m_Points)
    {
        out.m_Points.push_back({p[0], p[1], 0});
    }
    out.m_Faces = std::move(mesh->m_Triangles);
    for (auto edge : mesh->m_Arrangement.m_Graph.m_Segments)
    {
        out.m_Links.push_back({edge.m_From, edge.m_To});
    }
    return out;
}
GeometryResult<FleshGeometry> PrepareFlesh(const VolumeAsset& asset)
{
    auto rest = BuildVolumeRestData(asset);
    if (rest.HasValue() == false)
    {
        return MakeGeometryError(rest.GetError());
    }
    FleshGeometry out;
    out.m_Debug.m_Points = rest->m_Rest.m_Points;
    out.m_Debug.m_Faces = rest->m_Rest.m_Boundary;
    out.m_Rest = std::move(*rest);
    return out;
}
GeometryResult<FractureGeometry> PrepareFracture(std::span<const V> sites, const ConvexPolyhedron<double>& region)
{
    auto source = MakeRegionCell3D(region);
    if (source.HasValue() == false)
    {
        return MakeGeometryError(source.GetError());
    }
    auto diagram = ComputeBoundedVoronoi3D(sites, region);
    if (diagram.HasValue() == false)
    {
        return MakeGeometryError(diagram.GetError());
    }
    FractureGeometry out;
    auto& draw = out.m_Debug;
    double total = 0;
    for (auto& cell : diagram->m_Cells)
    {
        if (cell.m_Volume <= 0)
        {
            return MakeGeometryError(GeometryStatus::DegenerateElement);
        }
        total += cell.m_Volume;
        auto& shape = cell.m_Shape;
        if (shape.m_Vertices.size() >= UINT32_MAX - draw.m_Points.size())
        {
            return MakeGeometryError(GeometryStatus::CapacityExceeded);
        }
        Id offset = static_cast<Id>(draw.m_Points.size());
        draw.m_Points.insert(draw.m_Points.end(), shape.m_Vertices.begin(), shape.m_Vertices.end());
        for (Id i = 0; i < shape.m_Faces.GetFaceCount(); ++i)
        {
            auto f = shape.m_Faces.GetFace(i);
            for (size_t j = 2; j < f.size(); ++j)
            {
                draw.m_Faces.push_back({offset + f[0], offset + f[j - 1], offset + f[j]});
            }
        }
    }
    if (std::abs(total - source->m_Volume) > 1e-8 * source->m_Volume)
    {
        return MakeGeometryError(GeometryStatus::BrokenConnectivity);
    }
    out.m_Diagram = std::move(*diagram);
    return out;
}
GeometryResult<std::string> GeometryDebugSvg(const DebugGeometry& data)
{
    if (data.m_Points.empty())
    {
        return MakeGeometryError(GeometryStatus::EmptyInput);
    }
    std::ostringstream svg;
    svg.imbue(std::locale::classic());
    std::vector<math::DVec2> projected;
    double left = std::numeric_limits<double>::infinity();
    double top = left;
    double right = -left;
    double bottom = -top;
    for (auto p : data.m_Points)
    {
        // 斜投影。元の配列や単位を変えず、奥行き方向の辺も確認できるようにする。
        double x = p[0] + 0.35 * p[2];
        double y = -p[1] + 0.2 * p[2];
        if (std::isfinite(x) == false || std::isfinite(y) == false)
        {
            return MakeGeometryError(invalid);
        }
        projected.push_back({x, y});
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    double scale = std::max(right - left, bottom - top);
    if (scale == 0)
    {
        scale = 1;
    }
    if (std::isfinite(scale) == false)
    {
        return MakeGeometryError(invalid);
    }
    for (auto& p : projected)
    {
        p = (p - math::DVec2{left, top}) * (600.0 / scale);
    }
    svg << R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="-12 -12 624 624">)";
    for (auto f : data.m_Faces)
    {
        svg << R"(<polygon fill="none" stroke="#54718c" points=")";
        for (auto i : f)
        {
            if (i >= projected.size())
            {
                return MakeGeometryError(invalid);
            }
            svg << projected[i][0] << ',' << projected[i][1] << ' ';
        }
        svg << "\"/>";
    }
    for (auto edge : data.m_Links)
    {
        if (edge[0] >= projected.size() || edge[1] >= projected.size())
        {
            return MakeGeometryError(invalid);
        }
        auto a = projected[edge[0]];
        auto b = projected[edge[1]];
        svg << "<path stroke=\"#e26b31\" stroke-width=\"2\" d=\"M " << a[0] << ' ' << a[1] << " L " << b[0] << ' ' << b[1]
            << "\"/>";
    }
    for (auto p : projected)
    {
        svg << "<circle fill=\"#03685c\" r=\"3\" cx=\"" << p[0] << "\" cy=\"" << p[1] << "\"/>";
    }
    svg << "</svg>";
    return svg.str();
}
}
