// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA01 のテストです
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA01）。
// circumcentric の対角 Hodge star（BuildCircumcentricHodgeStar）について、解析値、⋆1・⋆2 が既存 BuildDiagonalHodgeStar と
// ビット一致すること、⋆0 の総和が総面積になること、負の ⋆0 と鈍角の面の診断、失敗入力を確かめ、DE03 の Poisson で
// ⋆0 を差し替えたときの誤差を既存（barycentric）と並べて記録します。判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp と Geometry/Core・Geometry/Topology（HalfEdgeMesh）の .cpp をリンクします。
#include "DecTestSupport.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DA01 開始時に固定）。
// - 解析値: 絶対誤差 1e−14（座標と期待値が 1 程度の単一・2 枚の三角形）。
// - 総和・既存との比較: ⋆0 の最大値に対する相対誤差 1e−12（DE02 の行列比較と同じ）。
// - Poisson: DE03 と同じ（PCG 相対残差 1e−12・上限 10000、メッシュ幅を半分にしたときの L2 誤差比 ≥ 3.0）。
constexpr double AnalyticTolerance = 1e-14;
constexpr double RelativeTolerance = 1e-12;
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;
constexpr double MinimumErrorRatio = 3.0;

double MaxAbs(const std::vector<double>& values)
{
    double result = 0.0;
    for (const double value : values)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

// 平面の正三角形だけからなる菱形のパッチ（(n + 1)² 頂点、2n² 面、+z から見て反時計回り）。
// 格子点 (i, j) の位置は i·(1, 0) + j·(1/2, √3/2) です。
SurfaceMesh MakeEquilateralPatch(std::uint32_t n)
{
    SurfaceMesh mesh;
    const double height = std::sqrt(3.0) / 2.0;
    for (std::uint32_t j = 0; j <= n; ++j)
    {
        for (std::uint32_t i = 0; i <= n; ++i)
        {
            mesh.m_Positions.push_back({static_cast<double>(i) + 0.5 * static_cast<double>(j), height * static_cast<double>(j), 0.0});
        }
    }
    for (std::uint32_t j = 0; j < n; ++j)
    {
        for (std::uint32_t i = 0; i < n; ++i)
        {
            const std::uint32_t a = j * (n + 1) + i;
            const std::uint32_t b = a + 1;
            const std::uint32_t c = a + n + 1;
            const std::uint32_t d = c + 1;
            mesh.m_Triangles.push_back({a, b, c});
            mesh.m_Triangles.push_back({b, d, c});
        }
    }
    return mesh;
}

// DE03 の 1 次関数再現と同じ、内部頂点を平面内でずらした正方形（鈍角の面を含み得る）。
SurfaceMesh MakePerturbedSquare(std::uint32_t n)
{
    SurfaceMesh mesh = MakeSquare(n);
    std::uint32_t moved = 0;
    for (MathDVec3& p : mesh.m_Positions)
    {
        if (p.x > 0.0 && p.x < 1.0 && p.y > 0.0 && p.y < 1.0)
        {
            p.x += 0.02 * std::sin(17.0 * static_cast<double>(moved));
            p.y += 0.02 * std::cos(11.0 * static_cast<double>(moved));
            ++moved;
        }
    }
    return mesh;
}

// 共有辺の両側の対角が約 157.4° の 2 枚（DE02 の TestNonPositiveStar1 と同じ構成）。
SurfaceMesh MakeObtusePair()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{0, 0, 0}, {2, 0, 0}, {1, 0.2, 0}, {1, -0.2, 0}};
    mesh.m_Triangles = {{0, 1, 2}, {1, 0, 3}};
    return mesh;
}

std::optional<Geo::DecCircumcentricHodgeStar2D> BuildCircumcentric(const SurfaceMesh& mesh, const DecMesh& dec)
{
    if (dec.m_Complex.has_value() == false)
    {
        return std::nullopt;
    }
    auto star = Geo::BuildCircumcentricHodgeStar(*dec.m_Complex, mesh.m_Positions);
    if (star.HasValue() == false)
    {
        return std::nullopt;
    }
    return std::move(*star);
}

bool NearlyEqual(double value, double expected)
{
    return std::abs(value - expected) <= AnalyticTolerance;
}

// 直角二等辺三角形 1 枚（直角の頂点 0、脚の長さ 1）。外心は斜辺の中点で、直角の頂点の Voronoi 面積は 1/4、
// 他の 2 頂点は 1/8（和は面積 1/2）。直角は鈍角ではないので鈍角の面は 0 です。
void TestRightTriangle()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    mesh.m_Triangles = {{0, 1, 2}};
    const DecMesh dec = BuildDec(mesh);
    const auto star = BuildCircumcentric(mesh, dec);
    const bool isValid = star.has_value() && NearlyEqual(star->m_Star.m_Star0[0], 0.25) &&
                         NearlyEqual(star->m_Star.m_Star0[1], 0.125) && NearlyEqual(star->m_Star.m_Star0[2], 0.125) &&
                         star->m_NonPositiveStar0Count == 0 && star->m_FirstNonPositiveStar0.IsValid() == false &&
                         star->m_ObtuseFaceCount == 0 && star->m_FirstObtuseFace.IsValid() == false;
    Check(isValid, "right isosceles triangle: star0 = (1/4, 1/8, 1/8), no obtuse face");
}

// 底辺 2・高さ h の二等辺三角形 (−1, 0)、(1, 0)、(0, h)。cot（底角）= 1/h、cot（頂角）= (h² − 1)/(2h) から
// 底辺の頂点の ⋆0 = (3h² − 1)/(8h)、頂点 (0, h) の ⋆0 = (1 + h²)/(4h)。h = 0.25（頂角約 152°）で底辺側は −0.40625、
// 頂点は 1.0625（和は面積 0.25）。
void TestObtuseTriangle()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{-1, 0, 0}, {1, 0, 0}, {0, 0.25, 0}};
    mesh.m_Triangles = {{0, 1, 2}};
    const DecMesh dec = BuildDec(mesh);
    const auto star = BuildCircumcentric(mesh, dec);
    const bool isValid = star.has_value() && NearlyEqual(star->m_Star.m_Star0[0], -0.40625) &&
                         NearlyEqual(star->m_Star.m_Star0[1], -0.40625) && NearlyEqual(star->m_Star.m_Star0[2], 1.0625) &&
                         star->m_NonPositiveStar0Count == 2 && star->m_FirstNonPositiveStar0.m_Value == 0 &&
                         star->m_ObtuseFaceCount == 1 && star->m_FirstObtuseFace.m_Value == 0;
    Check(isValid, "obtuse isosceles triangle: analytic signed star0, 2 non-positive vertices, 1 obtuse face");

    // 共有辺の対角が約 157.4° の 2 枚（底辺 2、高さ 0.2 の二等辺三角形 2 つ）。上の式で h = 0.2 を 2 回足し、
    // 頂点 0・1 は 2·(3·0.04 − 1)/1.6 = −1.1、頂点 2・3 は (1 + 0.04)/0.8 = 1.3。
    const SurfaceMesh pair = MakeObtusePair();
    const DecMesh pairDec = BuildDec(pair);
    const auto pairStar = BuildCircumcentric(pair, pairDec);
    const bool isPairValid = pairStar.has_value() && NearlyEqual(pairStar->m_Star.m_Star0[0], -1.1) &&
                             NearlyEqual(pairStar->m_Star.m_Star0[1], -1.1) && NearlyEqual(pairStar->m_Star.m_Star0[2], 1.3) &&
                             NearlyEqual(pairStar->m_Star.m_Star0[3], 1.3) && pairStar->m_NonPositiveStar0Count == 2 &&
                             pairStar->m_FirstNonPositiveStar0.m_Value == 0 && pairStar->m_ObtuseFaceCount == 2 &&
                             pairStar->m_FirstObtuseFace.m_Value == 0;
    Check(isPairValid, "obtuse pair: star0 = (-1.1, -1.1, 1.3, 1.3), 2 obtuse faces");
}

// 直角二等辺の n × n 格子（DE03 の正方形）。各セルの 2 枚の外心は対角線の中点に重なるので、⋆0 は正方格子の
// Voronoi セルをメッシュで切った面積になり、内部 h²、辺上 h²/2、角 h²/4（h = 1/n）。鈍角の面はありません。
void TestRightAngleGrid()
{
    const std::uint32_t n = 4;
    const SurfaceMesh mesh = MakeSquare(n);
    const DecMesh dec = BuildDec(mesh);
    const auto star = BuildCircumcentric(mesh, dec);
    bool isValid = star.has_value() && star->m_NonPositiveStar0Count == 0 && star->m_ObtuseFaceCount == 0;
    const double cell = 1.0 / static_cast<double>(n * n);
    for (std::uint32_t j = 0; isValid == true && j <= n; ++j)
    {
        for (std::uint32_t i = 0; i <= n; ++i)
        {
            const int boundaryAxes = static_cast<int>(i == 0 || i == n) + static_cast<int>(j == 0 || j == n);
            const double expected = cell / static_cast<double>(1 << boundaryAxes);
            isValid = isValid && std::abs(star->m_Star.m_Star0[j * (n + 1) + i] - expected) <= RelativeTolerance * cell;
        }
    }
    Check(isValid, "right-angle grid: star0 = h^2 interior, h^2/2 on edges, h^2/4 at corners");
}

struct NamedMesh
{
    const char* m_Name = "";
    SurfaceMesh m_Mesh;
};

std::vector<NamedMesh> MakeComparisonMeshes()
{
    std::vector<NamedMesh> meshes;
    meshes.push_back({"square 8", MakeSquare(8)});
    meshes.push_back({"perturbed square 8", MakePerturbedSquare(8)});
    meshes.push_back({"equilateral patch 6", MakeEquilateralPatch(6)});
    meshes.push_back({"octahedron", MakeOctahedron()});
    meshes.push_back({"hemisphere 4", MakeHemisphere(4)});
    meshes.push_back({"hemisphere 16", MakeHemisphere(16)});
    meshes.push_back({"obtuse pair", MakeObtusePair()});
    return meshes;
}

// ⋆1・⋆2 と ⋆1 の診断が既存 BuildDiagonalHodgeStar とビット一致し、⋆0 の総和が総面積（Σ 1/⋆2）に一致することを確かめます。
void TestAgainstBarycentric()
{
    std::printf("mesh                  V     F     sum(star0)-area  min star0     non-pos star0  obtuse faces\n");
    for (const NamedMesh& named : MakeComparisonMeshes())
    {
        const DecMesh dec = BuildDec(named.m_Mesh);
        const auto star = BuildCircumcentric(named.m_Mesh, dec);
        if (star.has_value() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        auto barycentric = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, named.m_Mesh.m_Positions);
        const bool isIdentical = barycentric.HasValue() && barycentric->m_Star1 == star->m_Star.m_Star1 &&
                                 barycentric->m_Star2 == star->m_Star.m_Star2 &&
                                 barycentric->m_NonPositiveStar1Count == star->m_Star.m_NonPositiveStar1Count &&
                                 barycentric->m_FirstNonPositiveStar1 == star->m_Star.m_FirstNonPositiveStar1;
        Check(isIdentical, "star1 and star2 are bit-identical to BuildDiagonalHodgeStar");

        double area = 0.0;
        for (const double star2 : star->m_Star.m_Star2)
        {
            area += 1.0 / star2;
        }
        double sum = 0.0;
        double minimum = std::numeric_limits<double>::infinity();
        for (const double star0 : star->m_Star.m_Star0)
        {
            sum += star0;
            minimum = std::min(minimum, star0);
        }
        const double scale = MaxAbs(star->m_Star.m_Star0);
        Check(std::abs(sum - area) <= RelativeTolerance * scale * static_cast<double>(star->m_Star.m_Star0.size()),
              "sum of circumcentric star0 equals total area");
        std::printf("%-21s %-5zu %-5zu %-16.3e %-13.6f %-14u %u\n", named.m_Name, named.m_Mesh.m_Positions.size(),
                    named.m_Mesh.m_Triangles.size(), sum - area, minimum, star->m_NonPositiveStar0Count, star->m_ObtuseFaceCount);
    }

    // 正三角形だけのメッシュでは外心と重心が一致するので、⋆0 は barycentric（面積 / 3）と一致します。
    for (const SurfaceMesh& mesh : {MakeEquilateralPatch(6), MakeOctahedron()})
    {
        const DecMesh dec = BuildDec(mesh);
        const auto star = BuildCircumcentric(mesh, dec);
        auto barycentric = dec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions)
                                                     : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        bool isValid = star.has_value() && barycentric.HasValue() && star->m_ObtuseFaceCount == 0;
        if (isValid == true)
        {
            const double scale = MaxAbs(barycentric->m_Star0);
            for (std::size_t vertex = 0; vertex < mesh.m_Positions.size(); ++vertex)
            {
                isValid = isValid && std::abs(star->m_Star.m_Star0[vertex] - barycentric->m_Star0[vertex]) <= RelativeTolerance * scale;
            }
        }
        Check(isValid, "equilateral mesh: circumcentric star0 equals barycentric star0");
    }
}

void TestFailures()
{
    const SurfaceMesh square = MakeSquare(1);
    const DecMesh dec = BuildDec(square);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "square complex");
        return;
    }
    auto tooFew = Geo::BuildCircumcentricHodgeStar(*dec.m_Complex, std::span(square.m_Positions).first(3));
    Check(tooFew.HasValue() == false && tooFew.GetError().m_Status == Geo::GeometryStatus::InvalidArgument,
          "position count mismatch fails with InvalidArgument");

    auto nonFinite = square.m_Positions;
    nonFinite[2].y = std::numeric_limits<double>::quiet_NaN();
    auto nan = Geo::BuildCircumcentricHodgeStar(*dec.m_Complex, nonFinite);
    Check(nan.HasValue() == false && nan.GetError().m_Status == Geo::GeometryStatus::NonFiniteInput && nan.GetError().m_Element == 2,
          "non-finite position fails with NonFiniteInput at the vertex");

    auto collinear = square.m_Positions;
    // DE02 と同じ: 面 1 (0, 3, 2) だけが退化します。
    collinear[3] = {0.0, 0.5, 0.0};
    auto degenerate = Geo::BuildCircumcentricHodgeStar(*dec.m_Complex, collinear);
    Check(degenerate.HasValue() == false && degenerate.GetError().m_Status == Geo::GeometryStatus::DegenerateElement &&
              degenerate.GetError().m_Element == 1,
          "degenerate face fails with DegenerateElement at the face");

    Geo::PolygonList quad;
    quad.AddFace(std::array<std::uint32_t, 4>{0, 1, 2, 3});
    auto quadMesh = Geo::HalfEdgeMesh::Build(4, quad);
    if (quadMesh.HasValue() == true)
    {
        auto quadComplex = Geo::DecComplex2D::Build(*quadMesh);
        const std::vector<MathDVec3> positions{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
        auto quadStar = quadComplex.HasValue()
                            ? Geo::BuildCircumcentricHodgeStar(*quadComplex, positions)
                            : Geo::GeometryResult<Geo::DecCircumcentricHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        Check(quadStar.HasValue() == false && quadStar.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
                  quadStar.GetError().m_Element == 0,
              "non-triangle face fails with InvalidArgument at the face");
    }
    else
    {
        Check(false, "quad half-edge mesh");
    }

    // 孤立頂点の ⋆0 は 0 で、⋆0 ≤ 0 の頂点として数えます。
    SurfaceMesh isolated = MakeSquare(1);
    isolated.m_Positions.push_back({5, 5, 5});
    const DecMesh isolatedDec = BuildDec(isolated);
    const auto isolatedStar = BuildCircumcentric(isolated, isolatedDec);
    Check(isolatedStar.has_value() && isolatedStar->m_Star.m_Star0.back() == 0.0 && isolatedStar->m_NonPositiveStar0Count == 1 &&
              isolatedStar->m_FirstNonPositiveStar0.m_Value == 4,
          "isolated vertex has zero star0 and is counted as non-positive");
}

// DE03 の Poisson で ⋆0 だけを差し替えた比較です。⋆1 は同じなので行列は同じで、右辺 ⋆0·f だけが変わります。
// 誤差は両方とも barycentric の ⋆0 で重み付けした L2 誤差で測り、同じ尺度で並べます。
using ScalarField = std::function<double(const MathDVec3&)>;

struct Comparison
{
    double m_BarycentricL2 = 0.0;
    double m_CircumcentricL2 = 0.0;
    std::size_t m_BarycentricIterations = 0;
    std::size_t m_CircumcentricIterations = 0;
    std::uint32_t m_NonPositiveStar0Count = 0;
    std::uint32_t m_ObtuseFaceCount = 0;
    bool m_IsValid = false;
};

Comparison SolveBoth(const SurfaceMesh& mesh, const ScalarField& exact, const ScalarField& source)
{
    Comparison comparison;
    const DecMesh dec = BuildDec(mesh);
    const auto circumcentric = BuildCircumcentric(mesh, dec);
    if (circumcentric.has_value() == false)
    {
        return comparison;
    }
    auto barycentric = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    if (barycentric.HasValue() == false)
    {
        return comparison;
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
    auto barycentricResult = Geo::SolveDecDirichletPoisson(*dec.m_Complex, *barycentric, f, mesh.m_Boundary, g, options);
    auto circumcentricResult = Geo::SolveDecDirichletPoisson(*dec.m_Complex, circumcentric->m_Star, f, mesh.m_Boundary, g, options);
    if (barycentricResult.HasValue() == false || circumcentricResult.HasValue() == false ||
        barycentricResult->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged ||
        circumcentricResult->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged)
    {
        return comparison;
    }
    double barycentricL2 = 0.0;
    double circumcentricL2 = 0.0;
    for (std::size_t vertex = 0; vertex < f.size(); ++vertex)
    {
        const double u = exact(mesh.m_Positions[vertex]);
        const double barycentricError = barycentricResult->m_Solution[vertex] - u;
        const double circumcentricError = circumcentricResult->m_Solution[vertex] - u;
        barycentricL2 += barycentric->m_Star0[vertex] * barycentricError * barycentricError;
        circumcentricL2 += barycentric->m_Star0[vertex] * circumcentricError * circumcentricError;
    }
    comparison.m_BarycentricL2 = std::sqrt(barycentricL2);
    comparison.m_CircumcentricL2 = std::sqrt(circumcentricL2);
    comparison.m_BarycentricIterations = barycentricResult->m_Solve.m_Iterations;
    comparison.m_CircumcentricIterations = circumcentricResult->m_Solve.m_Iterations;
    comparison.m_NonPositiveStar0Count = circumcentric->m_NonPositiveStar0Count;
    comparison.m_ObtuseFaceCount = circumcentric->m_ObtuseFaceCount;
    comparison.m_IsValid = true;
    return comparison;
}

void ComparePoisson(const char* name, const std::vector<std::uint32_t>& resolutions,
                    const std::function<SurfaceMesh(std::uint32_t)>& make, const ScalarField& exact, const ScalarField& source)
{
    std::printf("%s\n  n   bary L2      ratio   iters  circ L2      ratio   iters  non-pos star0  obtuse faces\n", name);
    bool isValid = true;
    bool isConverging = true;
    double previousBarycentric = 0.0;
    double previousCircumcentric = 0.0;
    for (const std::uint32_t resolution : resolutions)
    {
        const Comparison comparison = SolveBoth(make(resolution), exact, source);
        isValid = isValid && comparison.m_IsValid;
        double barycentricRatio = 0.0;
        double circumcentricRatio = 0.0;
        if (previousBarycentric > 0.0 && comparison.m_BarycentricL2 > 0.0 && comparison.m_CircumcentricL2 > 0.0)
        {
            barycentricRatio = previousBarycentric / comparison.m_BarycentricL2;
            circumcentricRatio = previousCircumcentric / comparison.m_CircumcentricL2;
            isConverging = isConverging && barycentricRatio >= MinimumErrorRatio && circumcentricRatio >= MinimumErrorRatio;
        }
        std::printf("  %-3u %-12.4e %-7.3f %-6zu %-12.4e %-7.3f %-6zu %-14u %u\n", resolution, comparison.m_BarycentricL2,
                    barycentricRatio, comparison.m_BarycentricIterations, comparison.m_CircumcentricL2, circumcentricRatio,
                    comparison.m_CircumcentricIterations, comparison.m_NonPositiveStar0Count, comparison.m_ObtuseFaceCount);
        previousBarycentric = comparison.m_BarycentricL2;
        previousCircumcentric = comparison.m_CircumcentricL2;
    }
    Check(isValid, "Poisson with both star0 solves and converges");
    Check(isConverging, "Poisson L2 error ratio per refinement >= 3.0 with both star0");
}

void TestPoissonComparison()
{
    const double pi = std::numbers::pi;
    ComparePoisson("square [0,1]^2, u = sin(pi x) sin(pi y)", {8, 16, 32, 64}, MakeSquare,
                   [=](const MathDVec3& p) { return std::sin(pi * p.x) * std::sin(pi * p.y); },
                   [=](const MathDVec3& p) { return 2.0 * pi * pi * std::sin(pi * p.x) * std::sin(pi * p.y); });
    ComparePoisson("unit hemisphere, u = z", {4, 8, 16, 32}, MakeHemisphere, [](const MathDVec3& p) { return p.z; },
                   [](const MathDVec3& p) { return 2.0 * p.z; });
}
}
}

int main()
{
    DecTest::TestRightTriangle();
    DecTest::TestObtuseTriangle();
    DecTest::TestRightAngleGrid();
    DecTest::TestAgainstBarycentric();
    DecTest::TestFailures();
    DecTest::TestPoissonComparison();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecCircumcentricTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecCircumcentricTests: all passed\n");
    return 0;
}
