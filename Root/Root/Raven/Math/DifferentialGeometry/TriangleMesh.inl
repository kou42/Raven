#pragma once

#include <map>
#include <numeric>
#include <numbers>
#include <queue>
#include <set>
#include <utility>

namespace Raven::math
{
namespace detail
{
inline std::size_t FindSurfaceCornerRoot(std::span<std::size_t> parents, std::size_t corner)
{
    while (parents[corner] != corner)
    {
        parents[corner] = parents[parents[corner]];
        corner = parents[corner];
    }
    return corner;
}

template<std::floating_point T>
T SurfaceLength(const Vector<T, 3>& v)
{
    return std::hypot(v.x, v.y, v.z);
}
}

template<std::floating_point T>
DifferentialTriangleMesh<T>::DifferentialTriangleMesh(SparseMatrix<T> stiffness)
    : m_Stiffness(std::move(stiffness))
{
}

template<std::floating_point T>
std::optional<DifferentialTriangleMesh<T>> DifferentialTriangleMesh<T>::Build(
    std::span<const Vector<T, 3>> positions, std::span<const TriangleIndices> triangles)
{
    using V = Vector<T, 3>;
    using Entry = typename SparseMatrix<T>::Entry;
    struct Edge
    {
        std::size_t m_FromCorner;
        std::size_t m_ToCorner;
        bool m_HasOpposite = false;
    };
    const auto size = positions.size();
    if (triangles.size() > std::numeric_limits<std::size_t>::max() / 12 ||
        std::ranges::any_of(positions, [](const V& p)
        {
            return std::isfinite(p.x) == false || std::isfinite(p.y) == false || std::isfinite(p.z) == false;
        }))
    {
        return std::nullopt;
    }
    std::vector<Face> faces;
    std::vector<T> mass(size);
    std::vector<T> angleSums(size);
    std::vector<V> normals(size);
    std::vector<Entry> entries;
    std::vector<std::size_t> parents(triangles.size() * 3);
    std::iota(parents.begin(), parents.end(), std::size_t{});
    std::map<std::pair<std::size_t, std::size_t>, Edge> edges;
    std::set<TriangleIndices> uniqueFaces;
    for (std::size_t index = 0; index < triangles.size(); ++index)
    {
        const auto& ids = triangles[index];
        auto sorted = ids;
        std::ranges::sort(sorted);
        if (sorted[2] >= size || sorted[0] == sorted[1] || sorted[1] == sorted[2] ||
            uniqueFaces.insert(sorted).second == false)
        {
            return std::nullopt;
        }
        const V a = positions[ids[1]] - positions[ids[0]];
        const V b = positions[ids[2]] - positions[ids[0]];
        const T scale = std::max({detail::SurfaceLength(a), detail::SurfaceLength(b), detail::SurfaceLength(b - a)});
        if (std::isfinite(scale) == false || scale == T{})
        {
            return std::nullopt;
        }
        const V scaledNormal = V::Cross(a / scale, b / scale);
        const T normalLength = detail::SurfaceLength(scaledNormal);
        // 角度が丸め誤差に近い面から巨大な余接重みや面勾配が生じるのを防ぎます。
        if (normalLength <= T{8} * std::numeric_limits<T>::epsilon())
        {
            return std::nullopt;
        }
        const T area = ((normalLength * T{0.5}) * scale) * scale;
        if (std::isfinite(area) == false || area / T{3} <= T{})
        {
            return std::nullopt;
        }
        const V normal = scaledNormal / normalLength;
        Face face{ids, {}, area};
        for (std::size_t local = 0; local < 3; ++local)
        {
            const std::size_t next = (local + 1) % 3;
            const std::size_t previous = (local + 2) % 3;
            const std::size_t p = ids[local];
            const std::size_t q = ids[next];
            const std::size_t r = ids[previous];
            const V pq = (positions[q] - positions[p]) / scale;
            const V pr = (positions[r] - positions[p]) / scale;
            const T dot = V::Dot(pq, pr);
            face.m_Gradients[local] = (V::Cross(normal, pr - pq) / normalLength) / scale;
            if (std::isfinite(detail::SurfaceLength(face.m_Gradients[local])) == false)
            {
                return std::nullopt;
            }
            mass[p] += area / T{3};
            angleSums[p] += std::atan2(normalLength, dot);
            normals[p] += normal * area;
            const T weight = (dot / normalLength) * T{0.5};
            entries.push_back({q, q, weight});
            entries.push_back({r, r, weight});
            entries.push_back({q, r, -weight});
            entries.push_back({r, q, -weight});

            const auto edgeKey = std::make_pair(std::min(p, q), std::max(p, q));
            const std::size_t from = index * 3 + local;
            const std::size_t to = index * 3 + next;
            const auto [position, inserted] = edges.try_emplace(edgeKey, Edge{from, to});
            if (inserted == false)
            {
                auto& edge = position->second;
                if (edge.m_HasOpposite == true ||
                    triangles[edge.m_FromCorner / 3][edge.m_FromCorner % 3] != q)
                {
                    return std::nullopt;
                }
                edge.m_HasOpposite = true;
                const auto fromRoot = detail::FindSurfaceCornerRoot(parents, from);
                const auto toRoot = detail::FindSurfaceCornerRoot(parents, to);
                parents[fromRoot] = detail::FindSurfaceCornerRoot(parents, edge.m_ToCorner);
                parents[toRoot] = detail::FindSurfaceCornerRoot(parents, edge.m_FromCorner);
            }
        }
        faces.push_back(face);
    }
    // 各頂点の面扇が一つにつながることを確認します。辺の検査だけでは蝶ネクタイ頂点を検出できません。
    const std::size_t noCorner = parents.size();
    std::vector<std::size_t> rootByVertex(size, noCorner);
    for (std::size_t corner = 0; corner < parents.size(); ++corner)
    {
        auto& root = rootByVertex[triangles[corner / 3][corner % 3]];
        const auto current = detail::FindSurfaceCornerRoot(parents, corner);
        if (root != noCorner && root != current)
        {
            return std::nullopt;
        }
        root = current;
    }
    auto stiffness = SparseMatrix<T>::FromCOO(size, size, entries);
    if (stiffness.has_value() == false)
    {
        return std::nullopt;
    }
    DifferentialTriangleMesh mesh(std::move(*stiffness));
    mesh.m_Positions.assign(positions.begin(), positions.end());
    mesh.m_Faces = std::move(faces);
    mesh.m_Mass = std::move(mass);
    mesh.m_AngleSums = std::move(angleSums);
    mesh.m_Normals = std::move(normals);
    mesh.m_Neighbors.resize(size);
    mesh.m_IsBoundary.resize(size);
    for (const auto& [ends, edge] : edges)
    {
        const auto [a, b] = ends;
        const T length = detail::SurfaceLength(positions[b] - positions[a]);
        mesh.m_Neighbors[a].push_back({b, length});
        mesh.m_Neighbors[b].push_back({a, length});
        if (edge.m_HasOpposite == false)
        {
            mesh.m_IsBoundary[a] = true;
            mesh.m_IsBoundary[b] = true;
        }
    }
    for (std::size_t i = 0; i < size; ++i)
    {
        if (std::isfinite(mesh.m_Mass[i]) == false || std::isfinite(mesh.m_AngleSums[i]) == false)
        {
            return std::nullopt;
        }
        const T length = detail::SurfaceLength(mesh.m_Normals[i]);
        if (std::isfinite(length) == false)
        {
            return std::nullopt;
        }
        if (length > T{})
        {
            mesh.m_Normals[i] /= length;
        }
    }
    return mesh;
}

template<std::floating_point T>
const SparseMatrix<T>& DifferentialTriangleMesh<T>::GetStiffness() const
{
    return m_Stiffness;
}

template<std::floating_point T>
std::span<const T> DifferentialTriangleMesh<T>::GetMassDiagonal() const
{
    return m_Mass;
}

template<std::floating_point T>
std::vector<SurfaceCurvature<T>> DifferentialTriangleMesh<T>::ComputeCurvature() const
{
    using V = Vector<T, 3>;
    std::vector<SurfaceCurvature<T>> result(m_Positions.size());
    const auto offsets = m_Stiffness.GetRowOffsets();
    const auto columns = m_Stiffness.GetColumnIndices();
    const auto values = m_Stiffness.GetValues();
    for (std::size_t vertex = 0; vertex < result.size(); ++vertex)
    {
        if (m_Mass[vertex] == T{})
        {
            continue;
        }
        auto& curvature = result[vertex];
        if (m_IsBoundary[vertex] == true)
        {
            curvature.m_BoundaryAngleDeficit = std::numbers::pi_v<T> - m_AngleSums[vertex];
            continue;
        }
        const T gaussian = (T{2} * std::numbers::pi_v<T> - m_AngleSums[vertex]) / m_Mass[vertex];
        if (std::isfinite(gaussian) == true)
        {
            curvature.m_Gaussian = gaussian;
        }
        V image;
        // 定数成分を差し引いてから加算すると、遠方の原点でも大きな平行移動分が打ち消されます。
        for (std::size_t entry = offsets[vertex]; entry < offsets[vertex + 1]; ++entry)
        {
            image += (m_Positions[columns[entry]] - m_Positions[vertex]) * values[entry];
        }
        const V mean = (image * T{0.5}) / m_Mass[vertex];
        if (std::isfinite(detail::SurfaceLength(mean)) == true)
        {
            curvature.m_MeanCurvatureNormal = mean;
        }
    }
    return result;
}
}

#include "Raven/Math/DifferentialGeometry/TriangleMeshAnalysis.inl"
