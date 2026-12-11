#include "Raven/Math/DifferentialGeometry/TriangleMesh.h"

#include <cstdio>

namespace
{
using namespace Raven::math;
int g_Failures = 0;

void Check(bool isValid, const char* pDescription)
{
    if (isValid == false)
    {
        ++g_Failures;
        std::fprintf(stderr, "Math expansion phase 4 failed: %s\n", pDescription);
    }
}

template<std::floating_point T>
void TestPlane()
{
    using V = Vector<T, 3>;
    using Mesh = DifferentialTriangleMesh<T>;
    constexpr std::size_t width = 13;
    constexpr std::size_t origin = 6 * width + 6;
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    std::vector<V> positions;
    std::vector<TriangleIndices> triangles;
    for (std::size_t y = 0; y < width; ++y)
    {
        for (std::size_t x = 0; x < width; ++x)
        {
            positions.emplace_back(static_cast<T>(x), static_cast<T>(y), T{});
            if (x + 1 < width && y + 1 < width)
            {
                const auto a = y * width + x;
                triangles.push_back({a, a + 1, a + width + 1});
                triangles.push_back({a, a + width + 1, a + width});
            }
        }
    }
    const auto disconnected = positions.size();
    positions.insert(positions.end(), {V{100, 100, 0}, V{300, 100, 0}, V{100, 300, 0}, V{0, 0, 20}});
    triangles.push_back({disconnected, disconnected + 1, disconnected + 2});
    const auto mesh = Mesh::Build(positions, triangles);
    Check(mesh.has_value(), "plane mesh assembly");
    if (mesh.has_value() == false)
    {
        return;
    }
    const auto& stiffness = mesh->GetStiffness();
    const auto offsets = stiffness.GetRowOffsets();
    const auto columns = stiffness.GetColumnIndices();
    const auto weights = stiffness.GetValues();
    bool isSymmetric = true;
    for (std::size_t row = 0; row < positions.size(); ++row)
    {
        for (std::size_t entry = offsets[row]; entry < offsets[row + 1]; ++entry)
        {
            const auto column = columns[entry];
            const auto range = columns.subspan(offsets[column], offsets[column + 1] - offsets[column]);
            const auto opposite = std::ranges::lower_bound(range, row);
            isSymmetric = isSymmetric && opposite != range.end() && *opposite == row &&
                weights[entry] == weights[offsets[column] + static_cast<std::size_t>(opposite - range.begin())];
        }
    }
    Check(isSymmetric, "cotangent stiffness symmetry");
    const std::vector<T> ones(positions.size(), T{1});
    std::vector<T> image(positions.size());
    Check(stiffness.Apply(ones, image) &&
          std::ranges::all_of(image, [](T value) { return std::abs(value) <= tolerance; }), "constant-field null space");
    const auto mass = mesh->GetMassDiagonal();
    Check(std::abs(mass[origin] - T{1}) <= tolerance && mass.back() == T{}, "lumped mass and isolated vertex");
    const auto curvature = mesh->ComputeCurvature();
    Check(curvature[origin].m_Gaussian.has_value() && std::abs(*curvature[origin].m_Gaussian) <= tolerance &&
          curvature[origin].m_MeanCurvatureNormal.has_value() &&
          curvature[origin].m_MeanCurvatureNormal->Length() <= tolerance, "zero plane curvature");
    Check(curvature[0].m_Gaussian.has_value() == false && curvature[0].m_BoundaryAngleDeficit.has_value() &&
          std::abs(*curvature[0].m_BoundaryAngleDeficit - std::numbers::pi_v<T> / T{2}) <= tolerance,
          "boundary corner deficit");
    const auto principal = mesh->EstimatePrincipalCurvature(origin);
    Check(principal.has_value() && std::abs(principal->m_Maximum) <= tolerance &&
          principal->m_MaximumDirection.has_value() == false, "principal directions undefined on plane");

    const std::array sources{origin, positions.size() - 1};
    const IterativeSolveOptions<T> options{T{64} * std::numeric_limits<T>::epsilon(), 1000};
    const auto edge = mesh->EdgeDistances(sources);
    const auto heat = mesh->HeatDistances(sources, T{1}, options);
    Check(edge.has_value() && (*edge)[origin + 3] == T{3} && std::isinf((*edge)[disconnected]) &&
          edge->back() == T{}, "edge distances and isolated source");
    Check(heat.has_value() && (*heat)[origin] == T{} && heat->back() == T{} && std::isinf((*heat)[disconnected]) &&
          std::abs((*heat)[origin + 3] - T{3}) < T{0.35f} &&
          std::abs((*heat)[origin + 3 * width + 3] - T{3} * std::sqrt(T{2})) < T{0.6f},
          "heat distances approximate planar straight lines");
    const std::array multiSources{origin, origin + 2, disconnected};
    const auto multiple = mesh->HeatDistances(multiSources, T{1}, options);
    Check(multiple.has_value() && (*multiple)[origin] == T{} && (*multiple)[origin + 2] == T{} &&
          (*multiple)[disconnected] == T{} && std::isfinite((*multiple)[disconnected + 1]) &&
          std::isinf(multiple->back()), "multiple heat sources and Poisson anchors");
    Check(mesh->HeatDistances(sources, T{}, options).has_value() == false &&
          mesh->HeatDistances(sources, T{1}, IterativeSolveOptions<T>{options.m_Tolerance, 0}).has_value() == false &&
          mesh->EdgeDistances(std::array{positions.size()}).has_value() == false, "invalid query and solve limit");
}

template<std::floating_point T>
void TestSphereAndInvalidMesh()
{
    using V = Vector<T, 3>;
    using Mesh = DifferentialTriangleMesh<T>;
    constexpr T pi = std::numbers::pi_v<T>;
    constexpr T radius = T{2};
    constexpr T tolerance = T{1024} * std::numeric_limits<T>::epsilon();
    std::vector<V> positions{{2, 0, 0}, {-2, 0, 0}, {0, 2, 0}, {0, -2, 0}, {0, 0, 2}, {0, 0, -2}};
    std::vector<TriangleIndices> triangles{{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4},
                                         {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}};
    const auto coarse = Mesh::Build(positions, triangles);
    Check(coarse.has_value(), "oriented octahedron");
    if (coarse.has_value() == false)
    {
        return;
    }
    const auto principal = coarse->EstimatePrincipalCurvature(0);
    Check(principal.has_value() && std::abs(principal->m_Maximum - T{1} / radius) <= tolerance &&
          std::abs(principal->m_Minimum - T{1} / radius) <= tolerance &&
          principal->m_MaximumDirection.has_value() == false, "sphere has equal principal curvatures");
    for (int level = 0; level < 3; ++level)
    {
        std::map<std::pair<std::size_t, std::size_t>, std::size_t> midpoints;
        std::vector<TriangleIndices> refined;
        const auto midpoint = [&](std::size_t a, std::size_t b)
        {
            const auto [it, inserted] = midpoints.try_emplace(
                std::make_pair(std::min(a, b), std::max(a, b)), positions.size());
            if (inserted == true)
            {
                positions.push_back((positions[a] + positions[b]).Normalized(T{}) * radius);
            }
            return it->second;
        };
        for (const auto& [a, b, c] : triangles)
        {
            const auto ab = midpoint(a, b);
            const auto bc = midpoint(b, c);
            const auto ca = midpoint(c, a);
            refined.insert(refined.end(), {{a, ab, ca}, {ab, b, bc}, {ca, bc, c}, {ab, bc, ca}});
        }
        triangles = std::move(refined);
    }
    const auto sphere = Mesh::Build(positions, triangles);
    Check(sphere.has_value(), "refined sphere");
    if (sphere.has_value())
    {
        const auto curvature = sphere->ComputeCurvature();
        T integrated{};
        T area{};
        T meanIntegrated{};
        bool isClosed = true;
        for (std::size_t i = 0; i < curvature.size(); ++i)
        {
            if (curvature[i].m_Gaussian.has_value() == false || curvature[i].m_MeanCurvatureNormal.has_value() == false)
            {
                isClosed = false;
                break;
            }
            const T mass = sphere->GetMassDiagonal()[i];
            area += mass;
            integrated += *curvature[i].m_Gaussian * mass;
            meanIntegrated += V::Dot(*curvature[i].m_MeanCurvatureNormal, positions[i] / radius) * mass;
        }
        Check(isClosed && std::abs(integrated - T{4} * pi) <= T{0.004f} &&
              std::abs(integrated / area - T{1} / (radius * radius)) < T{0.01f} &&
              std::abs(meanIntegrated / area - T{1} / radius) < T{0.025f}, "sphere Gaussian and mean curvature");
        const std::array sources{std::size_t{0}};
        const auto edges = sphere->EdgeDistances(sources);
        const auto heat = sphere->HeatDistances(sources, T{1},
            IterativeSolveOptions<T>{T{64} * std::numeric_limits<T>::epsilon(), 1000});
        const T exact = radius * pi / T{2};
        Check(edges.has_value() && std::abs((*edges)[2] - exact) < T{0.02f}, "sphere edge distance versus quarter arc");
        Check(heat.has_value() && std::abs((*heat)[2] - exact) < T{0.3f}, "sphere heat distance versus quarter arc");
    }
    const std::array plane{V{0, 0, 0}, V{1, 0, 0}, V{0, 1, 0}, V{1, 1, 0}, V{2, 0, 0}};
    Check(Mesh::Build(plane, std::array<TriangleIndices, 1>{{{0, 1, 4}}}).has_value() == false &&
          Mesh::Build(plane, std::array{TriangleIndices{0, 1, 2}, TriangleIndices{0, 1, 3}}).has_value() == false &&
          Mesh::Build(plane, std::array{TriangleIndices{0, 1, 2}, TriangleIndices{0, 3, 4}}).has_value() == false &&
          Mesh::Build(plane, std::array<TriangleIndices, 1>{{{0, 1, 9}}}).has_value() == false,
          "degenerate face, orientation, non-manifold vertex and invalid index");
}

template<std::floating_point T>
void TestCylinderDirections()
{
    using V = Vector<T, 3>;
    using Mesh = DifferentialTriangleMesh<T>;
    constexpr std::size_t slices = 24;
    constexpr std::size_t rings = 5;
    std::vector<V> positions;
    std::vector<TriangleIndices> triangles;
    for (std::size_t ring = 0; ring < rings; ++ring)
    {
        for (std::size_t slice = 0; slice < slices; ++slice)
        {
            const T angle = T{2} * std::numbers::pi_v<T> * static_cast<T>(slice) / static_cast<T>(slices);
            positions.emplace_back(T{2} * std::cos(angle), T{2} * std::sin(angle), static_cast<T>(ring));
            if (ring + 1 < rings)
            {
                const auto a = ring * slices + slice;
                const auto b = ring * slices + (slice + 1) % slices;
                triangles.push_back({a, b, b + slices});
                triangles.push_back({a, b + slices, a + slices});
            }
        }
    }
    const auto mesh = Mesh::Build(positions, triangles);
    const auto result = mesh.has_value() ? mesh->EstimatePrincipalCurvature(2 * slices) : std::nullopt;
    Check(result.has_value() && result->m_MaximumDirection.has_value() && result->m_MinimumDirection.has_value() &&
          std::abs(result->m_Maximum - T{0.5}) < T{0.01f} && std::abs(result->m_Minimum) < T{0.01f} &&
          std::abs(result->m_MaximumDirection->y) > T{0.99f} && std::abs(result->m_MinimumDirection->z) > T{0.99f},
          "cylinder curvature and circumferential/axial directions");
}
}

int main()
{
    TestPlane<float>();
    TestPlane<double>();
    TestSphereAndInvalidMesh<float>();
    TestSphereAndInvalidMesh<double>();
    TestCylinderDirections<float>();
    TestCylinderDirections<double>();
    if (g_Failures == 0)
    {
        std::puts("Math expansion phase 4 tests passed");
    }
    return g_Failures == 0 ? 0 : 1;
}
