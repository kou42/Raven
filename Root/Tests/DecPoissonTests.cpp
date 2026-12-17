// Computational Science ロードマップ Phase 4（DEC）DE03 のテストです（Raven_DEC_DE00_Baseline.md §6、§8 DE03）。
// 曲面の Dirichlet Poisson を、平面の正方形（製造解）と単位半球（解析解）の 2 つのメッシュ族で解き、誤差と収束、
// 既存 DifferentialTriangleMesh の K・集中質量で組んだ系との整合を確かめます。判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp と Geometry/Core・Geometry/Topology（HalfEdgeMesh）の .cpp をリンクします。
#include "DecTestSupport.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DE03 開始時に固定）。
// - PCG: 相対残差 1e−12、反復上限 10000。
// - 収束: メッシュ幅を半分にしたときの ⋆0 重み付き L2 誤差の比が 3.0 以上（2 次収束なら 4）。
// - 既存 DDG との整合: DEC の解を K u = M f（Dirichlet でない行）に代入した残差が ‖M f‖ の 1e−10 倍以下。
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double MinimumErrorRatio = 3.0;
constexpr double DdgResidualTolerance = 1e-10;

struct Level
{
    std::uint32_t m_Resolution = 0;
    std::uint32_t m_Unknowns = 0;
    std::size_t m_Iterations = 0;
    double m_L2Error = 0.0;
    double m_MaxError = 0.0;
    double m_DdgResidual = 0.0;
    bool m_IsValid = false;
};

using ScalarField = std::function<double(const MathDVec3&)>;

Level SolveLevel(const SurfaceMesh& mesh, std::uint32_t resolution, const ScalarField& exact, const ScalarField& source)
{
    Level level;
    level.m_Resolution = resolution;
    const DecMesh dec = BuildDec(mesh);
    const auto ddg = BuildDdg(mesh);
    if (dec.m_Complex.has_value() == false || ddg.has_value() == false)
    {
        return level;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    if (star.HasValue() == false)
    {
        return level;
    }
    std::vector<double> f(mesh.m_Positions.size());
    for (std::size_t vertex = 0; vertex < f.size(); ++vertex)
    {
        f[vertex] = source(mesh.m_Positions[vertex]);
    }
    std::vector<double> g;
    for (const std::uint32_t vertex : mesh.m_Boundary)
    {
        g.push_back(exact(mesh.m_Positions[vertex]));
    }
    const Raven::math::IterativeSolveOptions<double> options{SolveTolerance, SolveIterationLimit};
    auto result = Geo::SolveDecDirichletPoisson(*dec.m_Complex, *star, f, mesh.m_Boundary, g, options);
    if (result.HasValue() == false || result->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged)
    {
        return level;
    }
    level.m_Unknowns = result->m_UnknownCount;
    level.m_Iterations = result->m_Solve.m_Iterations;
    double l2 = 0.0;
    for (std::size_t vertex = 0; vertex < f.size(); ++vertex)
    {
        const double error = result->m_Solution[vertex] - exact(mesh.m_Positions[vertex]);
        l2 += star->m_Star0[vertex] * error * error;
        level.m_MaxError = std::max(level.m_MaxError, std::abs(error));
    }
    level.m_L2Error = std::sqrt(l2);

    // 既存 DDG の K と集中質量 M で、Dirichlet でない行の残差 K u − M f を測ります。
    std::vector<bool> isBoundary(f.size(), false);
    for (const std::uint32_t vertex : mesh.m_Boundary)
    {
        isBoundary[vertex] = true;
    }
    std::vector<double> ku(f.size());
    if (ddg->GetStiffness().Apply(result->m_Solution, ku) == false)
    {
        return level;
    }
    const auto mass = ddg->GetMassDiagonal();
    double residual = 0.0;
    double rhs = 0.0;
    for (std::size_t vertex = 0; vertex < f.size(); ++vertex)
    {
        if (isBoundary[vertex] == false)
        {
            const double mf = mass[vertex] * f[vertex];
            residual += (ku[vertex] - mf) * (ku[vertex] - mf);
            rhs += mf * mf;
        }
    }
    level.m_DdgResidual = std::sqrt(residual) / std::sqrt(rhs);
    level.m_IsValid = true;
    return level;
}

void TestFamily(const char* name, const std::vector<std::uint32_t>& resolutions,
                const std::function<SurfaceMesh(std::uint32_t)>& make, const ScalarField& exact, const ScalarField& source)
{
    std::vector<Level> levels;
    for (const std::uint32_t resolution : resolutions)
    {
        levels.push_back(SolveLevel(make(resolution), resolution, exact, source));
    }
    std::printf("%s\n  n  unknowns  PCG iters  L2 error     max error    ratio(L2)  DDG residual\n", name);
    bool isValid = true;
    bool isConverging = true;
    bool isConsistent = true;
    for (std::size_t index = 0; index < levels.size(); ++index)
    {
        const Level& level = levels[index];
        isValid = isValid && level.m_IsValid;
        double ratio = 0.0;
        if (index > 0 && level.m_L2Error > 0.0)
        {
            ratio = levels[index - 1].m_L2Error / level.m_L2Error;
            isConverging = isConverging && ratio >= MinimumErrorRatio;
        }
        isConsistent = isConsistent && level.m_DdgResidual <= DdgResidualTolerance;
        std::printf("  %-3u %-9u %-10zu %-12.4e %-12.4e %-10.3f %.3e\n", level.m_Resolution, level.m_Unknowns,
                    level.m_Iterations, level.m_L2Error, level.m_MaxError, ratio, level.m_DdgResidual);
    }
    Check(isValid, "all levels solve and converge");
    Check(isConverging, "L2 error ratio per refinement >= 3.0");
    Check(isConsistent, "DEC solution satisfies the DifferentialTriangleMesh system");
}

void TestConvergence()
{
    const double pi = std::numbers::pi;
    // 平面の正方形: u = sin(πx)·sin(πy)、−Δu = 2π²u、境界で u = 0。
    TestFamily("square [0,1]^2, u = sin(pi x) sin(pi y)", {8, 16, 32, 64}, MakeSquare,
               [=](const MathDVec3& p) { return std::sin(pi * p.x) * std::sin(pi * p.y); },
               [=](const MathDVec3& p) { return 2.0 * pi * pi * std::sin(pi * p.x) * std::sin(pi * p.y); });
    // 単位半球: u = z は単位球の Laplace–Beltrami の固有関数（−Δu = 2u）。赤道で u = 0。
    TestFamily("unit hemisphere, u = z", {4, 8, 16, 32}, MakeHemisphere, [](const MathDVec3& p) { return p.z; },
               [](const MathDVec3& p) { return 2.0 * p.z; });
}

// 平面メッシュの cotangent Laplacian は 1 次関数を厳密に再現する（内部頂点で L u = 0）ため、f = 0、g = 1 + 2x + 3y の
// 解は u = 1 + 2x + 3y に PCG の許容値の範囲で一致します。非零の Dirichlet 値を右辺へ移す符号の検査です。
// 内部頂点を平面内で動かした（z = 0 のまま）メッシュでも同じです。
void TestLinearReproduction()
{
    SurfaceMesh mesh = MakeSquare(8);
    std::uint32_t moved = 0;
    for (MathDVec3& p : mesh.m_Positions)
    {
        if (p.x > 0.0 && p.x < 1.0 && p.y > 0.0 && p.y < 1.0)
        {
            // 固定のずらし（乱数を使わず再現性を保つ）。セル幅 1/8 に対して十分小さく、面の向きは変わりません。
            p.x += 0.02 * std::sin(17.0 * static_cast<double>(moved));
            p.y += 0.02 * std::cos(11.0 * static_cast<double>(moved));
            ++moved;
        }
    }
    const DecMesh dec = BuildDec(mesh);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "linear reproduction complex");
        return;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    auto exact = [](const MathDVec3& p) { return 1.0 + 2.0 * p.x + 3.0 * p.y; };
    std::vector<double> g;
    for (const std::uint32_t vertex : mesh.m_Boundary)
    {
        g.push_back(exact(mesh.m_Positions[vertex]));
    }
    const std::vector<double> f(mesh.m_Positions.size(), 0.0);
    auto result = star.HasValue() ? Geo::SolveDecDirichletPoisson(*dec.m_Complex, *star, f, mesh.m_Boundary, g,
                                                             Raven::math::IterativeSolveOptions<double>{SolveTolerance, SolveIterationLimit})
                                  : Geo::GeometryResult<Geo::DecPoissonResult>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    double maxError = 0.0;
    bool isValid = result.HasValue() && result->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged;
    if (result.HasValue() == true)
    {
        for (std::size_t vertex = 0; vertex < mesh.m_Positions.size(); ++vertex)
        {
            maxError = std::max(maxError, std::abs(result->m_Solution[vertex] - exact(mesh.m_Positions[vertex])));
        }
    }
    std::printf("linear reproduction (perturbed square 8): max error %.3e\n", maxError);
    Check(isValid && maxError <= 1e-9, "linear function with non-zero Dirichlet values is reproduced");
}

bool FailsWith(const Geo::GeometryResult<Geo::DecPoissonResult>& result, Geo::GeometryStatus status, std::uint64_t element)
{
    return result.HasValue() == false && result.GetError().m_Status == status && result.GetError().m_Element == element;
}

void TestFailures()
{
    const SurfaceMesh mesh = MakeSquare(2);
    const DecMesh dec = BuildDec(mesh);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "square complex");
        return;
    }
    auto star = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    if (star.HasValue() == false)
    {
        Check(false, "square star");
        return;
    }
    const auto& complex = *dec.m_Complex;
    const std::vector<double> f(mesh.m_Positions.size(), 1.0);
    const std::vector<double> g(mesh.m_Boundary.size(), 0.0);
    const auto none = Geo::GeometryError::NoElement;

    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, *star, std::span(f).first(3), mesh.m_Boundary, g),
                    Geo::GeometryStatus::InvalidArgument, none),
          "source size mismatch fails");
    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, *star, f, mesh.m_Boundary, std::span(g).first(2)),
                    Geo::GeometryStatus::InvalidArgument, none),
          "dirichlet value count mismatch fails");
    Geo::DecHodgeStar2D shortStar = *star;
    shortStar.m_Star0.pop_back();
    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, shortStar, f, mesh.m_Boundary, g), Geo::GeometryStatus::InvalidArgument, none),
          "star size mismatch fails");
    auto nanSource = f;
    nanSource[4] = std::numeric_limits<double>::quiet_NaN();
    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, *star, nanSource, mesh.m_Boundary, g), Geo::GeometryStatus::NonFiniteInput, none),
          "non-finite source fails");
    auto outOfRange = mesh.m_Boundary;
    outOfRange[3] = 99;
    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, *star, f, outOfRange, g), Geo::GeometryStatus::IndexOutOfRange, 3),
          "out-of-range dirichlet vertex fails at its position");
    auto duplicate = mesh.m_Boundary;
    duplicate[5] = duplicate[1];
    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, *star, f, duplicate, g), Geo::GeometryStatus::DuplicateElement, 5),
          "duplicate dirichlet vertex fails at its second position");
    const std::vector<std::uint32_t> noBoundary;
    Check(FailsWith(Geo::SolveDecDirichletPoisson(complex, *star, f, noBoundary, std::vector<double>{}), Geo::GeometryStatus::InvalidArgument, 0),
          "no dirichlet vertex fails (singular system)");

    // 2 成分のうち一方だけに Dirichlet 頂点がある場合、もう一方の成分の最小頂点番号で失敗します。
    SurfaceMesh twoComponents = MakeSquare(1);
    const std::size_t offset = twoComponents.m_Positions.size();
    for (std::size_t vertex = 0; vertex < offset; ++vertex)
    {
        twoComponents.m_Positions.push_back(twoComponents.m_Positions[vertex] + MathDVec3{3.0, 0.0, 0.0});
    }
    const std::size_t triangleCount = twoComponents.m_Triangles.size();
    for (std::size_t triangle = 0; triangle < triangleCount; ++triangle)
    {
        auto copy = twoComponents.m_Triangles[triangle];
        for (auto& vertex : copy)
        {
            vertex += static_cast<std::uint32_t>(offset);
        }
        twoComponents.m_Triangles.push_back(copy);
    }
    twoComponents.m_Positions.push_back({9, 9, 9});
    const DecMesh twoDec = BuildDec(twoComponents);
    if (twoDec.m_Complex.has_value() == true)
    {
        auto twoStar = Geo::BuildDiagonalHodgeStar(*twoDec.m_Complex, twoComponents.m_Positions);
        const std::vector<double> twoF(twoComponents.m_Positions.size(), 1.0);
        const std::vector<std::uint32_t> firstOnly{0};
        const std::vector<double> zero{0.0};
        Check(twoStar.HasValue() &&
                  FailsWith(Geo::SolveDecDirichletPoisson(*twoDec.m_Complex, *twoStar, twoF, firstOnly, zero), Geo::GeometryStatus::InvalidArgument, 4),
              "component without dirichlet vertex fails at its smallest vertex");
        // 2 つ目の成分にも Dirichlet 頂点を置くと、残るのは孤立頂点（番号 8）です。
        const std::vector<std::uint32_t> both{0, 4};
        const std::vector<double> zeros{0.0, 0.0};
        Check(twoStar.HasValue() &&
                  FailsWith(Geo::SolveDecDirichletPoisson(*twoDec.m_Complex, *twoStar, twoF, both, zeros), Geo::GeometryStatus::InvalidArgument, 8),
              "isolated vertex without dirichlet condition fails");
        const std::vector<std::uint32_t> all{0, 4, 8};
        const std::vector<double> values{1.0, 2.0, 3.0};
        auto solved = twoStar.HasValue() ? Geo::SolveDecDirichletPoisson(*twoDec.m_Complex, *twoStar, twoF, all, values)
                                         : Geo::GeometryResult<Geo::DecPoissonResult>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        Check(solved.HasValue() && solved->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged &&
                  solved->m_Solution[8] == 3.0 && solved->m_UnknownCount == 6,
              "every component anchored: solves");
    }
    else
    {
        Check(false, "two-component complex");
    }

    // 全頂点が Dirichlet なら未知数 0 で、解は g そのもの。
    std::vector<std::uint32_t> allVertices(mesh.m_Positions.size());
    std::vector<double> allValues(mesh.m_Positions.size());
    for (std::uint32_t vertex = 0; vertex < allVertices.size(); ++vertex)
    {
        allVertices[vertex] = vertex;
        allValues[vertex] = static_cast<double>(vertex);
    }
    auto trivial = Geo::SolveDecDirichletPoisson(complex, *star, f, allVertices, allValues);
    Check(trivial.HasValue() && trivial->m_UnknownCount == 0 && trivial->m_Solve.m_Status == Raven::math::MatrixFreeStatus::Converged &&
              trivial->m_Solution == allValues,
          "all-dirichlet problem returns g");

    // 反復上限で止まった場合は失敗ではなく、状態で返します。Dirichlet 頂点の値は g のまま。
    const SurfaceMesh large = MakeSquare(16);
    const DecMesh largeDec = BuildDec(large);
    if (largeDec.m_Complex.has_value() == true)
    {
        auto largeStar = Geo::BuildDiagonalHodgeStar(*largeDec.m_Complex, large.m_Positions);
        const std::vector<double> largeF(large.m_Positions.size(), 1.0);
        const std::vector<double> largeG(large.m_Boundary.size(), 0.5);
        auto limited = largeStar.HasValue()
                           ? Geo::SolveDecDirichletPoisson(*largeDec.m_Complex, *largeStar, largeF, large.m_Boundary, largeG,
                                                      Raven::math::IterativeSolveOptions<double>{1e-12, 2})
                           : Geo::GeometryResult<Geo::DecPoissonResult>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        bool isValid = limited.HasValue() && limited->m_Solve.m_Status == Raven::math::MatrixFreeStatus::IterationLimit;
        if (limited.HasValue() == true)
        {
            for (const std::uint32_t vertex : large.m_Boundary)
            {
                isValid = isValid && limited->m_Solution[vertex] == 0.5;
            }
            isValid = isValid && std::all_of(limited->m_Solution.begin(), limited->m_Solution.end(),
                                             [](double value) { return std::isfinite(value); });
        }
        Check(isValid, "iteration limit is reported in m_Solve, not as failure");
    }
}
}
}

int main()
{
    DecTest::TestConvergence();
    DecTest::TestLinearReproduction();
    DecTest::TestFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecPoissonTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecPoissonTests: all passed\n");
    return 0;
}
