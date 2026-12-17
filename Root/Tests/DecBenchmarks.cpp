// Computational Science ロードマップ Phase 4（DEC）DE04 の計測です（Raven_DEC_DE00_Baseline.md §8 DE04）。
// 組立（HalfEdgeMesh、DecComplex2D、Hodge star、Laplacian）と Dirichlet Poisson の求解の時間、CSR の保持容量を、
// 既存 DifferentialTriangleMesh::Build（同じ cotangent 剛性と集中質量を組む）と並べて記録します。
// 時間は 5 回の中央値（参考値）。--quick は Debug 用に小さい寸法だけを測ります。結果の妥当性は Check で判定します。
#include "DecTestSupport.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
constexpr int RepeatCount = 5;

template<class TFunction>
double MedianMilliseconds(TFunction&& function)
{
    std::array<double, RepeatCount> times{};
    for (double& time : times)
    {
        const auto start = std::chrono::steady_clock::now();
        function();
        const auto end = std::chrono::steady_clock::now();
        time = std::chrono::duration<double, std::milli>(end - start).count();
    }
    std::sort(times.begin(), times.end());
    return times[RepeatCount / 2];
}

void Measure(const char* name, std::uint32_t resolution, const SurfaceMesh& mesh, const std::function<double(const MathDVec3&)>& source)
{
    const auto vertexCount = static_cast<std::uint32_t>(mesh.m_Positions.size());
    const Geo::PolygonList polygons = Geo::PolygonList::FromTriangles(mesh.m_Triangles);
    std::optional<Geo::HalfEdgeMesh> halfEdge;
    const double halfEdgeTime = MedianMilliseconds([&]
    {
        auto built = Geo::HalfEdgeMesh::Build(vertexCount, polygons);
        if (built.HasValue() == true)
        {
            halfEdge.emplace(std::move(*built));
        }
    });
    if (halfEdge.has_value() == false)
    {
        Check(false, name);
        return;
    }
    std::optional<Geo::DecComplex2D> complex;
    const double complexTime = MedianMilliseconds([&]
    {
        auto built = Geo::DecComplex2D::Build(*halfEdge);
        if (built.HasValue() == true)
        {
            complex.emplace(std::move(*built));
        }
    });
    if (complex.has_value() == false)
    {
        Check(false, name);
        return;
    }
    std::optional<Geo::DecHodgeStar2D> star;
    const double starTime = MedianMilliseconds([&]
    {
        auto built = Geo::BuildDiagonalHodgeStar(*complex, mesh.m_Positions);
        if (built.HasValue() == true)
        {
            star = std::move(*built);
        }
    });
    if (star.has_value() == false)
    {
        Check(false, name);
        return;
    }
    std::size_t laplacianBytes = 0;
    const double laplacianTime = MedianMilliseconds([&]
    {
        auto built = Geo::BuildDecLaplacian0(*complex, *star);
        laplacianBytes = built.HasValue() ? built->GetStorageBytes() : 0;
    });
    std::size_t ddgBytes = 0;
    const double ddgTime = MedianMilliseconds([&]
    {
        auto built = BuildDdg(mesh);
        ddgBytes = built.has_value() ? built->GetStiffness().GetStorageBytes() : 0;
    });

    std::vector<double> f(vertexCount);
    for (std::uint32_t vertex = 0; vertex < vertexCount; ++vertex)
    {
        f[vertex] = source(mesh.m_Positions[vertex]);
    }
    const std::vector<double> g(mesh.m_Boundary.size(), 0.0);
    const Raven::math::IterativeSolveOptions<double> options{1e-10, 100000};
    std::size_t iterations = 0;
    bool isConverged = true;
    const double solveTime = MedianMilliseconds([&]
    {
        auto solved = Geo::SolveDecDirichletPoisson(*complex, *star, f, mesh.m_Boundary, g, options);
        isConverged = isConverged && solved.HasValue() && solved->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged;
        iterations = solved.HasValue() ? solved->m_Solve.m_Iterations : 0;
    });
    Check(isConverged && laplacianBytes > 0 && ddgBytes > 0, name);
    std::printf("%-10s %-5u %-8u %-8u %-8u %-9.3f %-9.3f %-9.3f %-9.3f %-9.3f %-9.3f %-7zu %-10zu %-10zu %-10zu %zu\n", name,
                resolution, vertexCount, complex->GetEdgeCount(), complex->GetFaceCount(), halfEdgeTime, complexTime, starTime,
                laplacianTime, ddgTime, solveTime, iterations, complex->GetD0().GetStorageBytes(),
                complex->GetD1().GetStorageBytes(), laplacianBytes, ddgBytes);
}
}
}

int main(int argc, char** argv)
{
    const bool isQuick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    std::printf("DEC benchmarks (median of %d, ms). Poisson: f = 1 on square, f = 2z on hemisphere, g = 0, PCG tol 1e-10\n",
                DecTest::RepeatCount);
    std::printf("%-10s %-5s %-8s %-8s %-8s %-9s %-9s %-9s %-9s %-9s %-9s %-7s %-10s %-10s %-10s %s\n", "mesh", "n", "V", "E", "F",
                "halfedge", "complex", "star", "laplace", "ddgBuild", "solve", "iters", "d0 bytes", "d1 bytes", "L bytes",
                "ddg K bytes");
    const std::vector<std::uint32_t> squares = isQuick ? std::vector<std::uint32_t>{16, 32} : std::vector<std::uint32_t>{64, 128, 256};
    const std::vector<std::uint32_t> hemispheres = isQuick ? std::vector<std::uint32_t>{8, 16} : std::vector<std::uint32_t>{32, 64, 128};
    for (const std::uint32_t n : squares)
    {
        DecTest::Measure("square", n, DecTest::MakeSquare(n), [](const DecTest::MathDVec3&) { return 1.0; });
    }
    for (const std::uint32_t n : hemispheres)
    {
        DecTest::Measure("hemisphere", n, DecTest::MakeHemisphere(n), [](const DecTest::MathDVec3& p) { return 2.0 * p.z; });
    }
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecBenchmarks: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecBenchmarks: all checks passed\n");
    return 0;
}
