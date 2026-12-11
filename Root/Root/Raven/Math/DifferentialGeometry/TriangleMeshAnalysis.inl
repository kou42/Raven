#pragma once

namespace Raven::math
{
template<std::floating_point T>
std::optional<PrincipalCurvature<T>> DifferentialTriangleMesh<T>::EstimatePrincipalCurvature(std::size_t vertex) const
{
    using V = Vector<T, 3>;
    if (vertex >= m_Positions.size() || m_IsBoundary[vertex] == true || m_Mass[vertex] == T{})
    {
        return std::nullopt;
    }
    const V normal = m_Normals[vertex];
    if (normal.LengthSq() == T{})
    {
        return std::nullopt;
    }
    // 法線と最も離れた座標軸で接平面を張り、基底の正規化を安定させます。
    std::size_t axisIndex = 0;
    for (std::size_t i = 1; i < 3; ++i)
    {
        if (std::abs(normal[i]) < std::abs(normal[axisIndex]))
        {
            axisIndex = i;
        }
    }
    V axis;
    axis[axisIndex] = T{1};
    const V u = V::Cross(normal, axis).Normalized(T{});
    const V v = V::Cross(normal, u);
    T scale{};
    for (const auto& edge : m_Neighbors[vertex])
    {
        scale = std::max(scale, edge.m_Length);
    }
    Matrix<T, 3> system;
    V rhs;
    for (const auto& edge : m_Neighbors[vertex])
    {
        if (m_Normals[edge.m_Vertex].LengthSq() == T{})
        {
            continue;
        }
        const V delta = (m_Positions[edge.m_Vertex] - m_Positions[vertex]) / scale;
        const T x = V::Dot(delta, u);
        const T y = V::Dot(delta, v);
        const V dn = m_Normals[edge.m_Vertex] - normal;
        // 対称形状作用素 [a b; b c] の三成分を、法線の接平面方向の差から同時に推定します。
        const V rowU{x, y, 0};
        const V rowV{0, x, y};
        system = system + OuterProduct(rowU, rowU) + OuterProduct(rowV, rowV);
        rhs += rowU * V::Dot(dn, u) + rowV * V::Dot(dn, v);
    }
    const T tolerance = T{64} * std::numeric_limits<T>::epsilon();
    const auto fit = GaussianElimination(ToDense(system), ToDense(rhs), tolerance * system.Trace());
    if (fit.has_value() == false)
    {
        return std::nullopt;
    }
    const T center = (*fit)[0] * T{0.5} + (*fit)[2] * T{0.5};
    const T deviation = (*fit)[0] * T{0.5} - (*fit)[2] * T{0.5};
    const T radius = std::hypot(deviation, (*fit)[1]);
    PrincipalCurvature<T> result{(center + radius) / scale, (center - radius) / scale, {}, {}};
    if (std::isfinite(result.m_Maximum) == false || std::isfinite(result.m_Minimum) == false)
    {
        return std::nullopt;
    }
    if (radius > tolerance * std::max(std::abs(center), radius))
    {
        const T angle = std::atan2((*fit)[1], deviation) * T{0.5};
        result.m_MaximumDirection = u * std::cos(angle) + v * std::sin(angle);
        result.m_MinimumDirection = V::Cross(normal, *result.m_MaximumDirection);
    }
    return result;
}

template<std::floating_point T>
bool DifferentialTriangleMesh<T>::HasValidSources(std::span<const std::size_t> sources) const
{
    return sources.empty() == false && std::ranges::all_of(sources, [this](std::size_t source)
    {
        return source < m_Positions.size();
    });
}

template<std::floating_point T>
std::optional<std::vector<T>> DifferentialTriangleMesh<T>::EdgeDistances(std::span<const std::size_t> sources) const
{
    if (HasValidSources(sources) == false)
    {
        return std::nullopt;
    }
    using QueueEntry = std::pair<T, std::size_t>;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> pending;
    std::vector<T> distances(m_Positions.size(), std::numeric_limits<T>::infinity());
    for (const auto source : sources)
    {
        if (distances[source] != T{})
        {
            distances[source] = T{};
            pending.emplace(T{}, source);
        }
    }
    while (pending.empty() == false)
    {
        const auto [distance, vertex] = pending.top();
        pending.pop();
        if (distance != distances[vertex])
        {
            continue;
        }
        for (const auto& edge : m_Neighbors[vertex])
        {
            const T candidate = distance + edge.m_Length;
            if (candidate < distances[edge.m_Vertex])
            {
                distances[edge.m_Vertex] = candidate;
                pending.emplace(candidate, edge.m_Vertex);
            }
        }
    }
    return distances;
}

template<std::floating_point T>
std::optional<std::vector<T>> DifferentialTriangleMesh<T>::HeatDistances(
    std::span<const std::size_t> sources, T timeScale, const IterativeSolveOptions<T>& options) const
{
    using V = Vector<T, 3>;
    using Entry = typename SparseMatrix<T>::Entry;
    if (HasValidSources(sources) == false || timeScale <= T{} || std::isfinite(timeScale) == false ||
        detail::IsValidIterativeOptions(options) == false)
    {
        return std::nullopt;
    }
    const auto size = m_Positions.size();
    const T infinity = std::numeric_limits<T>::infinity();
    std::vector<T> distances(size, infinity);
    for (const auto source : sources)
    {
        distances[source] = T{};
    }
    if (m_Faces.empty() == true)
    {
        return distances;
    }
    std::vector<std::size_t> components(size, size);
    std::vector<std::size_t> queue;
    for (std::size_t vertex = 0; vertex < size; ++vertex)
    {
        if (components[vertex] != size)
        {
            continue;
        }
        queue.clear();
        queue.push_back(vertex);
        components[vertex] = vertex;
        for (std::size_t i = 0; i < queue.size(); ++i)
        {
            for (const auto& edge : m_Neighbors[queue[i]])
            {
                if (components[edge.m_Vertex] == size)
                {
                    components[edge.m_Vertex] = vertex;
                    queue.push_back(edge.m_Vertex);
                }
            }
        }
    }
    std::vector<std::size_t> anchors(size, size);
    for (const auto source : sources)
    {
        auto& anchor = anchors[components[source]];
        anchor = std::min(anchor, source);
    }
    // 離れた成分のメッシュ解像度が、拡散時間に影響しないようにします。
    std::vector<T> componentTime(size);
    std::vector<std::size_t> edgeCounts(size);
    for (std::size_t vertex = 0; vertex < size; ++vertex)
    {
        const auto component = components[vertex];
        if (anchors[component] == size)
        {
            continue;
        }
        for (const auto& edge : m_Neighbors[vertex])
        {
            if (vertex < edge.m_Vertex)
            {
                ++edgeCounts[component];
                auto& mean = componentTime[component];
                mean += (edge.m_Length - mean) / static_cast<T>(edgeCounts[component]);
            }
        }
    }
    for (std::size_t component = 0; component < size; ++component)
    {
        if (edgeCounts[component] > 0)
        {
            const T mean = componentTime[component];
            const T time = (mean * timeScale) * mean;
            if (std::isfinite(time) == false || time <= T{})
            {
                return std::nullopt;
            }
            componentTime[component] = time;
        }
    }
    const auto offsets = m_Stiffness.GetRowOffsets();
    const auto columns = m_Stiffness.GetColumnIndices();
    const auto values = m_Stiffness.GetValues();
    std::vector<Entry> entries;
    std::vector<T> rhs(size);
    std::vector<T> temperature(size);
    const auto solve = [&](std::span<T> solution)
    {
        const auto matrix = SparseMatrix<T>::FromCOO(size, size, entries);
        std::vector<T> diagonal(size);
        if (matrix.has_value() == false || matrix->GetDiagonal(diagonal) == false)
        {
            return false;
        }
        const auto jacobi = MatrixFreeJacobi<T>::FromDiagonal(diagonal);
        return jacobi.has_value() &&
            SolveMatrixFreePCG<T>(*matrix, rhs, solution, *jacobi, options).m_Status == MatrixFreeStatus::Converged;
    };
    // (M+tK)u=δ。始点のない成分と孤立頂点は恒等式で埋め、ゼロ質量での特異化を避けます。
    for (std::size_t row = 0; row < size; ++row)
    {
        if (anchors[components[row]] == size || m_Mass[row] == T{})
        {
            entries.push_back({row, row, T{1}});
            continue;
        }
        entries.push_back({row, row, m_Mass[row]});
        for (std::size_t i = offsets[row]; i < offsets[row + 1]; ++i)
        {
            entries.push_back({row, columns[i], componentTime[components[row]] * values[i]});
        }
    }
    for (const auto source : sources)
    {
        rhs[source] = T{1};
    }
    if (solve(temperature) == false)
    {
        return std::nullopt;
    }
    std::ranges::fill(rhs, T{});
    for (const auto& face : m_Faces)
    {
        const auto& indices = face.m_Indices;
        const V gradient = face.m_Gradients[1] * (temperature[indices[1]] - temperature[indices[0]]) +
            face.m_Gradients[2] * (temperature[indices[2]] - temperature[indices[0]]);
        const T length = detail::SurfaceLength(gradient);
        if (std::isfinite(length) == false)
        {
            return std::nullopt;
        }
        if (length == T{})
        {
            continue;
        }
        const V field = -gradient / length;
        for (std::size_t local = 0; local < 3; ++local)
        {
            rhs[indices[local]] += V::Dot(field, face.m_Gradients[local] * face.m_Area);
        }
    }
    entries.clear();
    for (std::size_t row = 0; row < size; ++row)
    {
        const auto anchor = anchors[components[row]];
        if (anchor == size || anchor == row)
        {
            entries.push_back({row, row, T{1}});
            rhs[row] = T{};
            continue;
        }
        // 成分ごとに始点を一つ固定し、その行と列を同時に除くことで対称性を保ちます。
        for (std::size_t i = offsets[row]; i < offsets[row + 1]; ++i)
        {
            if (columns[i] != anchor)
            {
                entries.push_back({row, columns[i], values[i]});
            }
        }
    }
    std::vector<T> potential(size);
    if (solve(potential) == false)
    {
        return std::nullopt;
    }
    std::vector<T> origins(size, infinity);
    for (const auto source : sources)
    {
        auto& origin = origins[components[source]];
        origin = std::min(origin, potential[source]);
    }
    for (std::size_t vertex = 0; vertex < size; ++vertex)
    {
        if (anchors[components[vertex]] != size)
        {
            const T distance = potential[vertex] - origins[components[vertex]];
            if (std::isfinite(distance) == false)
            {
                return std::nullopt;
            }
            distances[vertex] = std::max(T{}, distance);
        }
    }
    for (const auto source : sources)
    {
        distances[source] = T{};
    }
    return distances;
}
}
