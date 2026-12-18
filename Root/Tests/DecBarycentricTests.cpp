// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA02 のテストです
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA02）。
// barycentric の対角 Hodge star（BuildBarycentricHodgeStar）について、解析値、⋆1 が常に正であること、⋆0・⋆2 が既存
// BuildDiagonalHodgeStar とビット一致すること、正三角形で既存（circumcentric）の ⋆1 と一致すること、DEC Laplacian の
// 対称性と定数零空間、失敗入力を確かめ、DE03 の Poisson で ⋆1 を差し替えたときの誤差を既存と並べて記録します。
// 判定は Check で数えるため Release でも有効です。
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
// 閾値（DA02 開始時に固定）。
// - 解析値: 絶対誤差 1e−14（座標と期待値が 1 程度）。
// - 既存との比較・Laplacian の行和: 最大値に対する相対誤差 1e−12（DE02 の行列比較と同じ）。
// - Poisson: PCG 相対残差 1e−12・上限 10000 で収束すること（DE03 と同じ）だけを判定します。barycentric の d0ᵀ⋆1d0 は
//   P1 剛性と異なるため、誤差と誤差比は判定せず記録します（DA00 Baseline §4 DA02「推測では判定しない」）。
constexpr double AnalyticTolerance = 1e-14;
constexpr double RelativeTolerance = 1e-12;
constexpr double SolveTolerance = 1e-12;
constexpr std::size_t SolveIterationLimit = 10000;

double MaxAbs(const std::vector<double>& values)
{
    double result = 0.0;
    for (const double value : values)
    {
        result = std::max(result, std::abs(value));
    }
    return result;
}

std::optional<Geo::DecHodgeStar2D> BuildBarycentric(const SurfaceMesh& mesh, const DecMesh& dec)
{
    if (dec.m_Complex.has_value() == false)
    {
        return std::nullopt;
    }
    auto star = Geo::BuildBarycentricHodgeStar(*dec.m_Complex, mesh.m_Positions);
    if (star.HasValue() == false)
    {
        return std::nullopt;
    }
    return std::move(*star);
}

double EdgeLength(const SurfaceMesh& mesh, const Geo::DecEdge& edge)
{
    return (mesh.m_Positions[edge.m_Target.m_Value] - mesh.m_Positions[edge.m_Origin.m_Value]).Length();
}

// 直角二等辺三角形 1 枚（直角の頂点 0、脚の長さ 1）。重心 (1/3, 1/3) から脚の中点までは √5/6、斜辺の中点までは √2/6 なので、
// 脚の ⋆1 = √5/6、斜辺の ⋆1 = (√2/6)/√2 = 1/6（cotan では 0.5 と 0）。
void TestRightTriangle()
{
    SurfaceMesh mesh;
    mesh.m_Positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    mesh.m_Triangles = {{0, 1, 2}};
    const DecMesh dec = BuildDec(mesh);
    const auto star = BuildBarycentric(mesh, dec);
    bool isValid = star.has_value() && star->m_NonPositiveStar1Count == 0 && star->m_FirstNonPositiveStar1.IsValid() == false;
    for (std::uint32_t edge = 0; isValid == true && edge < dec.m_Complex->GetEdgeCount(); ++edge)
    {
        const bool isHypotenuse = EdgeLength(mesh, dec.m_Complex->GetEdge(Geo::EdgeIndex{edge})) > 1.0;
        const double expected = isHypotenuse ? 1.0 / 6.0 : std::sqrt(5.0) / 6.0;
        isValid = isValid && std::abs(star->m_Star1[edge] - expected) <= AnalyticTolerance;
    }
    Check(isValid, "right isosceles triangle: star1 = sqrt(5)/6 on legs, 1/6 on hypotenuse");
}

// DE02 の鈍角の 2 枚（底辺 2、高さ 0.2）。共有辺の中点 (1, 0) から各面の重心 (1, ±0.2/3) までは 0.2/3 なので、
// 共有辺の ⋆1 = (0.4/3)/2 = 1/15 で正（cotan では −2.4）。
void TestObtusePair()
{
    const SurfaceMesh mesh = MakeObtusePair();
    const DecMesh dec = BuildDec(mesh);
    const auto star = BuildBarycentric(mesh, dec);
    bool isValid = star.has_value() && star->m_NonPositiveStar1Count == 0;
    bool hasShared = false;
    for (std::uint32_t edge = 0; isValid == true && edge < dec.m_Complex->GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge& decEdge = dec.m_Complex->GetEdge(Geo::EdgeIndex{edge});
        isValid = isValid && star->m_Star1[edge] > 0.0;
        if (decEdge.m_IsBoundary == false)
        {
            hasShared = true;
            isValid = isValid && std::abs(star->m_Star1[edge] - 1.0 / 15.0) <= AnalyticTolerance;
        }
    }
    Check(isValid && hasShared, "obtuse pair: shared edge star1 = 1/15 (positive), no non-positive star1");
}

// 直角二等辺の 4×4 格子（DE03 の正方形）。対角線は両側の重心まで h√2/6 ずつで ⋆1 = 1/3（cotan では 0）。
// 縦横の辺は片側 h√5/6 なので、内部の辺は √5/3、境界の辺は √5/6。
void TestRightAngleGrid()
{
    const SurfaceMesh mesh = MakeSquare(4);
    const DecMesh dec = BuildDec(mesh);
    const auto star = BuildBarycentric(mesh, dec);
    bool isValid = star.has_value() && star->m_NonPositiveStar1Count == 0;
    for (std::uint32_t edge = 0; isValid == true && edge < dec.m_Complex->GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge& decEdge = dec.m_Complex->GetEdge(Geo::EdgeIndex{edge});
        const MathDVec3 direction = mesh.m_Positions[decEdge.m_Target.m_Value] - mesh.m_Positions[decEdge.m_Origin.m_Value];
        const bool isDiagonal = direction.x != 0.0 && direction.y != 0.0;
        double expected = std::sqrt(5.0) / 3.0;
        if (isDiagonal == true)
        {
            expected = 1.0 / 3.0;
        }
        else if (decEdge.m_IsBoundary == true)
        {
            expected = std::sqrt(5.0) / 6.0;
        }
        isValid = isValid && std::abs(star->m_Star1[edge] - expected) <= AnalyticTolerance;
    }
    Check(isValid, "right-angle grid: star1 = 1/3 on diagonals, sqrt(5)/3 interior, sqrt(5)/6 boundary");
}

struct NamedMesh
{
    const char* m_Name = "";
    SurfaceMesh m_Mesh;
};

// ⋆0・⋆2 が既存とビット一致し、⋆1 が全辺で正、Laplacian が対称で L·1 = 0 であることを確かめ、
// ⋆1 の既存（cotan）との差を記録します。
void TestAgainstCotan()
{
    std::vector<NamedMesh> meshes;
    meshes.push_back({"square 8", MakeSquare(8)});
    meshes.push_back({"perturbed square 8", MakePerturbedSquare(8)});
    meshes.push_back({"equilateral patch 6", MakeEquilateralPatch(6)});
    meshes.push_back({"octahedron", MakeOctahedron()});
    meshes.push_back({"hemisphere 4", MakeHemisphere(4)});
    meshes.push_back({"hemisphere 16", MakeHemisphere(16)});
    meshes.push_back({"obtuse pair", MakeObtusePair()});
    std::printf("mesh                  E     min star1     max|bary-cotan|  cotan non-pos  max|L*1|/max|L|\n");
    for (const NamedMesh& named : meshes)
    {
        const DecMesh dec = BuildDec(named.m_Mesh);
        const auto star = BuildBarycentric(named.m_Mesh, dec);
        if (star.has_value() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        auto cotan = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, named.m_Mesh.m_Positions);
        const bool isIdentical = cotan.HasValue() && cotan->m_Star0 == star->m_Star0 && cotan->m_Star2 == star->m_Star2;
        Check(isIdentical, "star0 and star2 are bit-identical to BuildDiagonalHodgeStar");

        double minimum = std::numeric_limits<double>::infinity();
        double difference = 0.0;
        for (std::size_t edge = 0; edge < star->m_Star1.size(); ++edge)
        {
            minimum = std::min(minimum, star->m_Star1[edge]);
            if (cotan.HasValue() == true)
            {
                difference = std::max(difference, std::abs(star->m_Star1[edge] - cotan->m_Star1[edge]));
            }
        }
        Check(minimum > 0.0 && star->m_NonPositiveStar1Count == 0, "barycentric star1 is positive on every edge");

        auto laplacian = Geo::BuildDecLaplacian0(*dec.m_Complex, *star);
        double rowSum = std::numeric_limits<double>::infinity();
        if (laplacian.HasValue() == true)
        {
            const auto entries = ToMap(*laplacian);
            bool isSymmetric = true;
            double largest = 0.0;
            for (const auto& [key, value] : entries)
            {
                const auto transposed = entries.find({key.second, key.first});
                isSymmetric = isSymmetric && transposed != entries.end() && transposed->second == value;
                largest = std::max(largest, std::abs(value));
            }
            const std::vector<double> ones(named.m_Mesh.m_Positions.size(), 1.0);
            std::vector<double> product(ones.size());
            if (laplacian->Apply(ones, product) == true)
            {
                rowSum = MaxAbs(product) / largest;
            }
            Check(isSymmetric, "barycentric Laplacian is exactly symmetric");
        }
        Check(rowSum <= RelativeTolerance, "barycentric Laplacian annihilates constants");
        std::printf("%-21s %-5zu %-13.6f %-16.3e %-14u %.3e\n", named.m_Name, star->m_Star1.size(), minimum, difference,
                    cotan.HasValue() ? cotan->m_NonPositiveStar1Count : 0U, rowSum);
    }

    // 正三角形だけのメッシュでは重心と外心が一致するので、⋆1 は既存（cotan、circumcentric）と一致します。
    for (const SurfaceMesh& mesh : {MakeEquilateralPatch(6), MakeOctahedron()})
    {
        const DecMesh dec = BuildDec(mesh);
        const auto star = BuildBarycentric(mesh, dec);
        auto cotan = dec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions)
                                               : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        bool isValid = star.has_value() && cotan.HasValue();
        if (isValid == true)
        {
            const double scale = MaxAbs(cotan->m_Star1);
            for (std::size_t edge = 0; edge < star->m_Star1.size(); ++edge)
            {
                isValid = isValid && std::abs(star->m_Star1[edge] - cotan->m_Star1[edge]) <= RelativeTolerance * scale;
            }
        }
        Check(isValid, "equilateral mesh: barycentric star1 equals cotan star1");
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
    auto tooFew = Geo::BuildBarycentricHodgeStar(*dec.m_Complex, std::span(square.m_Positions).first(3));
    Check(tooFew.HasValue() == false && tooFew.GetError().m_Status == Geo::GeometryStatus::InvalidArgument,
          "position count mismatch fails with InvalidArgument");

    auto nonFinite = square.m_Positions;
    nonFinite[2].y = std::numeric_limits<double>::quiet_NaN();
    auto nan = Geo::BuildBarycentricHodgeStar(*dec.m_Complex, nonFinite);
    Check(nan.HasValue() == false && nan.GetError().m_Status == Geo::GeometryStatus::NonFiniteInput && nan.GetError().m_Element == 2,
          "non-finite position fails with NonFiniteInput at the vertex");

    auto collinear = square.m_Positions;
    // DE02 と同じ: 面 1 (0, 3, 2) だけが退化します。
    collinear[3] = {0.0, 0.5, 0.0};
    auto degenerate = Geo::BuildBarycentricHodgeStar(*dec.m_Complex, collinear);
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
        auto quadStar = quadComplex.HasValue() ? Geo::BuildBarycentricHodgeStar(*quadComplex, positions)
                                               : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
        Check(quadStar.HasValue() == false && quadStar.GetError().m_Status == Geo::GeometryStatus::InvalidArgument &&
                  quadStar.GetError().m_Element == 0,
              "non-triangle face fails with InvalidArgument at the face");
    }
    else
    {
        Check(false, "quad half-edge mesh");
    }
}

// DE03 の Poisson で ⋆1 だけを差し替えた比較です（⋆0 は同じ）。誤差は両方とも ⋆0 重み付きの L2 で測ります。
using ScalarField = std::function<double(const MathDVec3&)>;

struct Comparison
{
    double m_CotanL2 = 0.0;
    double m_BarycentricL2 = 0.0;
    double m_BarycentricMax = 0.0;
    std::size_t m_CotanIterations = 0;
    std::size_t m_BarycentricIterations = 0;
    bool m_IsValid = false;
};

Comparison SolveBoth(const SurfaceMesh& mesh, const ScalarField& exact, const ScalarField& source)
{
    Comparison comparison;
    const DecMesh dec = BuildDec(mesh);
    const auto barycentric = BuildBarycentric(mesh, dec);
    if (barycentric.has_value() == false)
    {
        return comparison;
    }
    auto cotan = Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions);
    if (cotan.HasValue() == false)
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
    auto cotanResult = Geo::SolveDecDirichletPoisson(*dec.m_Complex, *cotan, f, mesh.m_Boundary, g, options);
    auto barycentricResult = Geo::SolveDecDirichletPoisson(*dec.m_Complex, *barycentric, f, mesh.m_Boundary, g, options);
    if (cotanResult.HasValue() == false || barycentricResult.HasValue() == false ||
        cotanResult->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged ||
        barycentricResult->m_Solve.m_Status != Raven::math::MatrixFreeStatus::Converged)
    {
        return comparison;
    }
    double cotanL2 = 0.0;
    double barycentricL2 = 0.0;
    for (std::size_t vertex = 0; vertex < f.size(); ++vertex)
    {
        const double u = exact(mesh.m_Positions[vertex]);
        const double cotanError = cotanResult->m_Solution[vertex] - u;
        const double barycentricError = barycentricResult->m_Solution[vertex] - u;
        cotanL2 += cotan->m_Star0[vertex] * cotanError * cotanError;
        barycentricL2 += cotan->m_Star0[vertex] * barycentricError * barycentricError;
        comparison.m_BarycentricMax = std::max(comparison.m_BarycentricMax, std::abs(barycentricError));
    }
    comparison.m_CotanL2 = std::sqrt(cotanL2);
    comparison.m_BarycentricL2 = std::sqrt(barycentricL2);
    comparison.m_CotanIterations = cotanResult->m_Solve.m_Iterations;
    comparison.m_BarycentricIterations = barycentricResult->m_Solve.m_Iterations;
    comparison.m_IsValid = true;
    return comparison;
}

void ComparePoisson(const char* name, const std::vector<std::uint32_t>& resolutions,
                    const std::function<SurfaceMesh(std::uint32_t)>& make, const ScalarField& exact, const ScalarField& source)
{
    std::printf("%s\n  n   cotan L2     ratio   iters  bary L2      ratio   iters  bary max err\n", name);
    bool isValid = true;
    double previousCotan = 0.0;
    double previousBarycentric = 0.0;
    for (const std::uint32_t resolution : resolutions)
    {
        const Comparison comparison = SolveBoth(make(resolution), exact, source);
        isValid = isValid && comparison.m_IsValid;
        double cotanRatio = 0.0;
        double barycentricRatio = 0.0;
        if (previousCotan > 0.0 && comparison.m_CotanL2 > 0.0 && comparison.m_BarycentricL2 > 0.0)
        {
            cotanRatio = previousCotan / comparison.m_CotanL2;
            barycentricRatio = previousBarycentric / comparison.m_BarycentricL2;
        }
        std::printf("  %-3u %-12.4e %-7.3f %-6zu %-12.4e %-7.3f %-6zu %.4e\n", resolution, comparison.m_CotanL2, cotanRatio,
                    comparison.m_CotanIterations, comparison.m_BarycentricL2, barycentricRatio, comparison.m_BarycentricIterations,
                    comparison.m_BarycentricMax);
        previousCotan = comparison.m_CotanL2;
        previousBarycentric = comparison.m_BarycentricL2;
    }
    Check(isValid, "Poisson with both star1 solves and converges");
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
    DecTest::TestObtusePair();
    DecTest::TestRightAngleGrid();
    DecTest::TestAgainstCotan();
    DecTest::TestFailures();
    DecTest::TestPoissonComparison();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecBarycentricTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecBarycentricTests: all passed\n");
    return 0;
}
