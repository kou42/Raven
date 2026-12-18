// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA07 のテスト（体積 Poisson）です
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA07）。
// 単位立方体の製造解 u = sin(πx)sin(πy)sin(πz)（f = 3π²u、境界で 0）での誤差と誤差比、独立に組んだ P1 剛性への代入残差、
// 1 次関数の再現、PCG の未収束が失敗ではなく結果で返ること、Dirichlet 頂点のない成分の失敗を確かめます。
// 判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp、Geometry/Core・Geometry/Topology の .cpp に加え、BuildTetMesh・BuildDelaunay3D のため
// scripts/test-windows-dec.ps1 の $homologySources をリンクします。
#include "DecTestSupport.h"
#include "Raven/Geometry/DEC/DecHodgeStar3D.h"
#include "Raven/Geometry/DEC/DecPoisson.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <random>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DA07 開始時に固定。DE03 の 2 次元と同じ値）。
// - PCG: 相対残差 1e−12、反復上限 10000。
// - 収束: メッシュ幅を半分にしたときの ⋆0 重み付き L2 誤差の比が 3.0 以上（2 次収束なら 4）。
// - P1 との整合: DEC の解を独立の P1 剛性 K と ⋆0（集中質量）の K u = ⋆0 f（Dirichlet でない行）に代入した残差が ‖⋆0 f‖ の 1e−10 倍以下。
// - 1 次関数の再現: 最大誤差 1e−9 以下。
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double MinimumErrorRatio = 3.0;
constexpr double ResidualTolerance = 1e-10;
constexpr double LinearTolerance = 1e-9;

using ScalarField = std::function<double(const MathDVec3&)>;

struct VolumeProblem
{
    Geo::TetMesh m_Mesh;
    std::optional<Geo::DecComplex3D> m_Complex;
    std::optional<Geo::DecHodgeStar3D> m_Star;
    std::vector<std::uint32_t> m_Boundary;
};

// 単位立方体の Freudenthal 分割（n × n × n）。jitter > 0 なら内部の頂点を格子幅 × jitter 以内でずらします。
VolumeProblem MakeCubeProblem(std::uint32_t n, double jitter, std::mt19937& random)
{
    VolumeProblem problem;
    GridSolid solid = MakeGridSolid(n, n, n, {});
    std::uniform_real_distribution<double> distribution(-jitter, jitter);
    for (MathDVec3& point : solid.m_Points)
    {
        const bool isInterior = point[0] > 0.0 && point[0] < static_cast<double>(n) && point[1] > 0.0 &&
                                point[1] < static_cast<double>(n) && point[2] > 0.0 && point[2] < static_cast<double>(n);
        if (isInterior == true && jitter > 0.0)
        {
            point = point + MathDVec3{distribution(random), distribution(random), distribution(random)};
        }
        point = point / static_cast<double>(n);
    }
    auto mesh = Geo::BuildTetMesh(solid.m_Points, solid.m_Cells);
    if (mesh.HasValue() == false)
    {
        return problem;
    }
    problem.m_Mesh = *mesh;
    auto complex = Geo::DecComplex3D::Build(problem.m_Mesh);
    if (complex.HasValue() == false)
    {
        return problem;
    }
    problem.m_Complex.emplace(std::move(*complex));
    auto star = Geo::BuildDiagonalHodgeStar3D(*problem.m_Complex, problem.m_Mesh.m_Points);
    if (star.HasValue() == true)
    {
        problem.m_Star = *star;
    }
    // 境界の三角形（1 セルだけに含まれる）の頂点を Dirichlet 頂点にします。
    std::vector<bool> isBoundary(problem.m_Complex->GetVertexCount(), false);
    for (std::uint32_t face = 0; face < problem.m_Complex->GetFaceCount(); ++face)
    {
        const Geo::DecFace3D& decFace = problem.m_Complex->GetFace(Geo::FaceIndex{face});
        if (decFace.m_IsBoundary == true)
        {
            for (const Geo::VertexIndex vertex : decFace.m_Vertices)
            {
                isBoundary[vertex.m_Value] = true;
            }
        }
    }
    for (std::uint32_t vertex = 0; vertex < isBoundary.size(); ++vertex)
    {
        if (isBoundary[vertex] == true)
        {
            problem.m_Boundary.push_back(vertex);
        }
    }
    return problem;
}

struct Level
{
    std::uint32_t m_Resolution = 0;
    std::uint32_t m_Unknowns = 0;
    std::size_t m_Iterations = 0;
    double m_L2Error = 0.0;
    double m_MaxError = 0.0;
    double m_Residual = 0.0;
    std::uint32_t m_NonPositiveStar1 = 0;
    bool m_IsValid = false;
};

Level SolveLevel(const VolumeProblem& problem, std::uint32_t resolution, const ScalarField& exact, const ScalarField& source)
{
    Level level;
    level.m_Resolution = resolution;
    if (problem.m_Star.has_value() == false)
    {
        return level;
    }
    const std::vector<MathDVec3>& points = problem.m_Mesh.m_Points;
    std::vector<double> f(points.size());
    for (std::size_t vertex = 0; vertex < points.size(); ++vertex)
    {
        f[vertex] = source(points[vertex]);
    }
    std::vector<double> g;
    for (const std::uint32_t vertex : problem.m_Boundary)
    {
        g.push_back(exact(points[vertex]));
    }
    const Raven::math::IterativeSolveOptions<double> options{SolveTolerance, SolveIterationLimit};
    auto result = Geo::SolveDecDirichletPoisson(*problem.m_Complex, *problem.m_Star, f, problem.m_Boundary, g, options);
    if (result.HasValue() == false || result->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged)
    {
        return level;
    }
    level.m_Unknowns = result->m_UnknownCount;
    level.m_Iterations = result->m_Solve.m_Iterations;
    level.m_NonPositiveStar1 = problem.m_Star->m_NonPositiveStar1Count;
    double l2 = 0.0;
    for (std::size_t vertex = 0; vertex < points.size(); ++vertex)
    {
        const double error = result->m_Solution[vertex] - exact(points[vertex]);
        l2 += problem.m_Star->m_Star0[vertex] * error * error;
        level.m_MaxError = std::max(level.m_MaxError, std::abs(error));
    }
    level.m_L2Error = std::sqrt(l2);

    // 独立の P1 剛性 K と ⋆0 で、Dirichlet でない行の残差 K u − ⋆0 f を測ります。
    std::vector<bool> isBoundary(points.size(), false);
    for (const std::uint32_t vertex : problem.m_Boundary)
    {
        isBoundary[vertex] = true;
    }
    std::vector<double> ku(points.size(), 0.0);
    for (const auto& [position, value] : AssembleP1Stiffness3D(points, problem.m_Mesh.m_Cells))
    {
        ku[position.first] += value * result->m_Solution[position.second];
    }
    double residual = 0.0;
    double rhs = 0.0;
    for (std::size_t vertex = 0; vertex < points.size(); ++vertex)
    {
        if (isBoundary[vertex] == false)
        {
            const double mf = problem.m_Star->m_Star0[vertex] * f[vertex];
            residual += (ku[vertex] - mf) * (ku[vertex] - mf);
            rhs += mf * mf;
        }
    }
    level.m_Residual = std::sqrt(residual) / std::sqrt(rhs);
    level.m_IsValid = true;
    return level;
}

void TestFamily(const char* name, double jitter, const ScalarField& exact, const ScalarField& source)
{
    std::mt19937 random(20261218);
    std::printf("%s\n  n   unknowns  PCG iters  L2 error     max error    ratio(L2)  P1 residual  star1<=0\n", name);
    std::vector<Level> levels;
    for (const std::uint32_t n : {4u, 8u, 16u})
    {
        levels.push_back(SolveLevel(MakeCubeProblem(n, jitter, random), n, exact, source));
    }
    bool isValid = true;
    bool isConverging = true;
    bool isConsistent = true;
    for (std::size_t index = 0; index < levels.size(); ++index)
    {
        const Level& level = levels[index];
        isValid = isValid && level.m_IsValid;
        isConsistent = isConsistent && level.m_Residual <= ResidualTolerance;
        double ratio = 0.0;
        if (index > 0)
        {
            ratio = levels[index - 1].m_L2Error / level.m_L2Error;
            isConverging = isConverging && ratio >= MinimumErrorRatio;
        }
        std::printf("  %-3u %-9u %-10zu %-12.4e %-12.4e %-10.3f %-12.3e %u\n", level.m_Resolution, level.m_Unknowns, level.m_Iterations,
                    level.m_L2Error, level.m_MaxError, ratio, level.m_Residual, level.m_NonPositiveStar1);
    }
    Check(isValid, "all levels solve and converge");
    Check(isConverging, "L2 error ratio per refinement >= 3.0");
    Check(isConsistent, "DEC solution satisfies the independent P1 system");
}

void TestManufactured()
{
    const double pi = std::numbers::pi;
    const ScalarField sine = [pi](const MathDVec3& p) { return std::sin(pi * p[0]) * std::sin(pi * p[1]) * std::sin(pi * p[2]); };
    const ScalarField sineSource = [pi, sine](const MathDVec3& p) { return 3.0 * pi * pi * sine(p); };
    // 一様な Freudenthal 分割では d0ᵀ⋆1d0 が 7 点差分と同じになり、格子上の sin の積はその固有ベクトルなので、PCG は 1 反復で
    // 収束します。求解を実際に通すため、固有ベクトルでない多項式の解と、内部の頂点をずらした格子でも同じ判定をします。
    auto bubble = [](double t) { return t * (1.0 - t); };
    const ScalarField polynomial = [bubble](const MathDVec3& p) { return bubble(p[0]) * bubble(p[1]) * bubble(p[2]); };
    const ScalarField polynomialSource = [bubble](const MathDVec3& p)
    { return 2.0 * (bubble(p[1]) * bubble(p[2]) + bubble(p[0]) * bubble(p[2]) + bubble(p[0]) * bubble(p[1])); };
    TestFamily("unit cube, u = sin(pi x) sin(pi y) sin(pi z)", 0.0, sine, sineSource);
    TestFamily("perturbed unit cube (interior jitter 0.1 h), u = sin(pi x) sin(pi y) sin(pi z)", 0.1, sine, sineSource);
    TestFamily("perturbed unit cube (interior jitter 0.1 h), u = x(1-x) y(1-y) z(1-z)", 0.1, polynomial, polynomialSource);

    // 一様な格子では、この多項式の解は頂点で丸め誤差の範囲で再現されました（DA07 の最初の実行で最大誤差 7.8e−16。
    // 誤差比は意味を持たないため、比ではなく最大誤差を 1 次関数の再現と同じ閾値で判定します。Roadmap §20 に記録）。
    std::mt19937 random(20261218);
    std::printf("unit cube, u = x(1-x) y(1-y) z(1-z): max error");
    bool isExact = true;
    for (const std::uint32_t n : {4u, 8u, 16u})
    {
        const Level level = SolveLevel(MakeCubeProblem(n, 0.0, random), n, polynomial, polynomialSource);
        isExact = isExact && level.m_IsValid && level.m_MaxError <= LinearTolerance;
        std::printf(" n=%u %.3e (%zu iters)", n, level.m_MaxError, level.m_Iterations);
    }
    std::printf("\n");
    Check(isExact, "polynomial solution is reproduced at the vertices of the uniform grid");
}

void TestLinearReproduction()
{
    // P1 で厳密に表せる 1 次関数は、f = 0 と境界値だけから内部でも再現されます（ずらした格子と Delaunay の乱数点群）。
    const ScalarField linear = [](const MathDVec3& p) { return 1.0 + 2.0 * p[0] - p[1] + 0.5 * p[2]; };
    const ScalarField zero = [](const MathDVec3&) { return 0.0; };
    std::mt19937 random(7);
    VolumeProblem perturbed = MakeCubeProblem(6, 0.15, random);
    const Level level = SolveLevel(perturbed, 6, linear, zero);
    Check(level.m_IsValid && level.m_MaxError <= LinearTolerance, "linear function is reproduced on a perturbed grid");
    std::printf("linear reproduction, perturbed cube 6: max error %.3e (star1<=0: %u)\n", level.m_MaxError, level.m_NonPositiveStar1);
}

void TestSolverStatusAndFailures()
{
    std::mt19937 random(11);
    const VolumeProblem problem = MakeCubeProblem(4, 0.0, random);
    if (problem.m_Star.has_value() == false)
    {
        Check(false, "cube 4 problem");
        return;
    }
    const std::vector<double> f(problem.m_Mesh.m_Points.size(), 1.0);
    const std::vector<double> g(problem.m_Boundary.size(), 0.0);
    // 反復上限 1 回: 失敗ではなく、m_Solve.m_Status が IterationLimit の結果が返ります。
    auto limited = Geo::SolveDecDirichletPoisson(*problem.m_Complex, *problem.m_Star, f, problem.m_Boundary, g,
                                                 Raven::math::IterativeSolveOptions<double>{SolveTolerance, 1});
    Check(limited.HasValue() && limited->m_Solve.m_Status == Raven::math::MatrixFreeStatus::IterationLimit,
          "PCG iteration limit is reported in the result, not as a failure");
    // Dirichlet 頂点がない（全体が 1 つの成分）: InvalidArgument、m_Element は成分の最小頂点番号 0。
    auto noBoundary = Geo::SolveDecDirichletPoisson(*problem.m_Complex, *problem.m_Star, f, std::vector<std::uint32_t>{},
                                                    std::vector<double>{});
    Check(noBoundary.HasValue() == false && noBoundary.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
              noBoundary.GetError().m_Element == 0,
          "component without Dirichlet vertices fails with InvalidArgument");
    // 長さの不一致。
    Geo::DecHodgeStar3D shortStar = *problem.m_Star;
    shortStar.m_Star1.pop_back();
    auto shortResult = Geo::SolveDecDirichletPoisson(*problem.m_Complex, shortStar, f, problem.m_Boundary, g);
    Check(shortResult.HasValue() == false && shortResult.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
              shortResult.GetError().m_Element == Geo::GeometryError::NoElement,
          "mismatched star length fails with InvalidArgument");
}
}
}

int main()
{
    DecTest::TestManufactured();
    DecTest::TestLinearReproduction();
    DecTest::TestSolverStatusAndFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecPoisson3DTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecPoisson3DTests: all passed\n");
    return 0;
}
