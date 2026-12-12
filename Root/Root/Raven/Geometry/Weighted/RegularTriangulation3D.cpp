#include "Raven/Geometry/Weighted/RegularTriangulation3D.h"
#include "Raven/Geometry/Core/InputNormalization.h"
#include <cmath>

namespace Raven::geometry
{
GeometryResult<RegularVolume> BuildRegular3D(std::span<const math::DVec3> sites, std::span<const double> weights)
{
    if (weights.size() != sites.size())
    {
        return MakeGeometryError(GeometryStatus::InvalidArgument);
    }
    auto normalized = NormalizePoints<double, 3>(sites);
    if (normalized.HasValue() == false)
    {
        return MakeGeometryError(normalized.GetError());
    }
    auto& owner = normalized->m_UniqueToInput;
    std::vector<double> uniqueWeights(owner.size());
    for (std::uint32_t i = 0; i < sites.size(); ++i)
    {
        if (std::isfinite(weights[i]) == false)
        {
            return MakeGeometryError(GeometryStatus::NonFiniteInput, i);
        }
        const std::uint32_t j = normalized->m_InputToUnique[i].m_Value;
        if (weights[i] > weights[owner[j]])
        {
            owner[j] = i;
        }
        uniqueWeights[j] = weights[owner[j]];
    }
    auto mesh = detail::TriangulateUniqueSites3D(normalized->m_Points, uniqueWeights);
    if (mesh.HasValue() == false)
    {
        return MakeGeometryError(mesh.GetError());
    }
    // 後続の挿入で既存の頂点が消える場合もあるため、最終的なセルから可視性を集計する。
    std::vector<bool> hidden(sites.size(), true);
    for (auto& t : mesh->m_Cells)
    {
        for (auto& v : t)
        {
            v = owner[v];
            hidden[v] = false;
        }
    }
    for (auto& f : mesh->m_Boundary)
    {
        for (auto& v : f)
        {
            v = owner[v];
        }
    }
    mesh->m_Points.assign(sites.begin(), sites.end());
    return RegularVolume{std::move(*mesh), std::move(hidden)};
}
}
